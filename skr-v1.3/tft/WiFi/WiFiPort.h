#ifndef _WIFI_PORT_H_
#define _WIFI_PORT_H_

// Connects WiFiLink to the UART3 connector. Nothing else uses this port:
// no G-code is read from it and no printer message is sent to it

#ifdef __cplusplus
extern "C" {
#endif

#include "SerialConnection.h"

#define WIFI_PORT PORT_3  // UART3 connector, "P3" in config.ini

void wifiPortReceive(const char * line, uint16_t len);  // called in Serial_GetFromUART()
void wifiPortLoop(void);                                // called in loopBackEnd()

#ifdef __cplusplus
}
#endif

#endif
