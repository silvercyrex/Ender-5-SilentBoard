; Run ONCE from the printer's SD card after updating from the old firmware.
; Switches a BLTouch V3.1 from 5V output (set by the old 2.0.9.1 config) to
; open-drain output, which is what the 4.2.7 board's probe pin needs.
; Same steps as Marlin's BLTouch::mode_conv_proc(false). Older probes and clones
; ignore the mode commands. Raise the nozzle at least 20 mm above the bed first.
; Nothing moves or heats; only the probe pin goes down and back up.
M117 BLTouch: OD mode
M280 P0 S10   ; deploy
G4 P1000
M280 P0 S150  ; open-drain mode
G4 P1000
M280 P0 S130  ; store the mode in the probe
G4 P1000
M280 P0 S150  ; open-drain mode
G4 P1000
M280 P0 S90   ; stow
G4 P1000
M117 BLTouch OD done
