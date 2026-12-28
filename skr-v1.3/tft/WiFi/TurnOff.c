#include "TurnOff.h"
#include <stddef.h>
#include "WiFiLink.h"

static TURN_OFF_STATE state = TURN_OFF_NONE;
static uint32_t stateTime = 0;   // when the state began
static uint32_t knownTime = 0;   // when the temperature was last known
static uint32_t offTime = 0;     // when the heaters were last switched off
static void (* heatersOffCb)(void) = NULL;

static void setState(TURN_OFF_STATE newState, uint32_t now)
{
  state = newState;
  stateTime = now;
}

static void askPi(uint32_t now)
{
  setState(TURN_OFF_ASKING, now);
  wifiLinkPowerOff();
}

static void startCooling(uint32_t now)
{
  knownTime = offTime = now;
  heatersOffCb();
  setState(TURN_OFF_COOLING, now);
}

TURN_OFF_STATE turnOffStart(const TURN_OFF_INPUT * in, void (* heatersOff)(void))
{
  heatersOffCb = heatersOff;

  if (in->printing)
  {
    state = TURN_OFF_REFUSED;
    return state;
  }

  // with the heaters on, this may be a print from the Pi that started before the screen did
  if (in->fault || (in->tempKnown && in->heating))
    setState(TURN_OFF_CHECKING, in->now);
  else
    startCooling(in->now);

  return state;
}

TURN_OFF_STATE turnOffStep(const TURN_OFF_INPUT * in)
{
  if (state == TURN_OFF_NONE || state == TURN_OFF_REFUSED || state == TURN_OFF_DONE) return state;

  // a print from the Pi has started meanwhile. After BYE that is not possible any more
  if (in->printing && state != TURN_OFF_WAITING)
  {
    state = TURN_OFF_REFUSED;
    return state;
  }

  // after a fault nobody knows whether the heat is under control. Without power it is, so nothing is waited for but the Pi
  if (in->fault && state < TURN_OFF_ASKING)
  {
    askPi(in->now);
    return state;
  }

  // heaters on and moving: a print that the screen does not know. Leave its heaters alone
  if (in->heating && in->working && state != TURN_OFF_WAITING)
  {
    state = TURN_OFF_REFUSED;
    return state;
  }

  if (state == TURN_OFF_CHECKING)
  {
    if (!in->heating || in->now - stateTime >= TURN_OFF_CHECK_MS)
      startCooling(in->now);

    return state;
  }

  if (in->tempKnown) knownTime = in->now;

  if (in->heating && in->now - offTime >= TURN_OFF_REPEAT_MS)
  {
    offTime = in->now;
    heatersOffCb();
  }

  switch (state)
  {
    case TURN_OFF_COOLING:
      if (in->now - knownTime >= TURN_OFF_BLIND_FROM)
      {
        setState(TURN_OFF_BLIND, in->now);
      }
      else if (in->tempKnown && in->nozzle < TURN_OFF_TEMP && !in->heating)
      {
        askPi(in->now);
      }
      break;

    case TURN_OFF_BLIND:
      if (in->tempKnown)
      {
        setState(TURN_OFF_COOLING, in->now);
      }
      else if (in->now - stateTime >= TURN_OFF_BLIND_MS)
      {
        askPi(in->now);
      }
      break;

    case TURN_OFF_ASKING:
      if (wifiInfo->lastTask != WIFI_TASK_POWEROFF) break;

      if (wifiInfo->result == WIFI_RESULT_REFUSED)
        state = TURN_OFF_REFUSED;
      else if (wifiInfo->result == WIFI_RESULT_DONE)
        setState(TURN_OFF_WAITING, in->now);
      else if (wifiInfo->result == WIFI_RESULT_SILENT)
      {
        // there may be no Pi at all. If there was one, or it may still be starting, give it the time
        bool maybeThere = wifiInfo->state != WIFI_UNKNOWN || in->now < WIFI_STARTUP_MS;

        setState(maybeThere ? TURN_OFF_WAITING : TURN_OFF_DONE, in->now);
      }
      break;

    case TURN_OFF_WAITING:
      if (in->now - stateTime >= TURN_OFF_PI_MS) setState(TURN_OFF_DONE, in->now);
      break;

    default:
      break;
  }

  return state;
}

uint16_t turnOffSecondsLeft(uint32_t now)
{
  uint32_t total = (state == TURN_OFF_BLIND) ? TURN_OFF_BLIND_MS : TURN_OFF_PI_MS;
  uint32_t passed = now - stateTime;

  return (passed >= total) ? 0 : (total - passed + 999) / 1000;
}

void turnOffCancel(void)
{
  state = TURN_OFF_NONE;
}
