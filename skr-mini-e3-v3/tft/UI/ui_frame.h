// The settings file of the printer frame: an Ender 5 with BLTouch. The same for the SKR Mini E3 V3.0 and the SKR V1.3.
// A value that the printer reports (sensor place, soft limits, number of maps) is read from it. These are only for before that.
#pragma once
#define FRAME_X_MIN          16   // the head touches the frame at 15
#define FRAME_X_MAX         240
#define FRAME_Y_MIN           0
#define FRAME_Y_MAX         230
#define FRAME_Z_MAX         300
#define FRAME_PARK_X_MIN     26   // R9: further left the sensor touches the frame
#define FRAME_CENTRE_X      112
#define FRAME_CENTRE_Y      115
#define FRAME_SENSOR_X      -42   // M851, from the nozzle
#define FRAME_SENSOR_Y       -5
#define FRAME_MESH_N         10   // points in one direction, GRID_MAX_POINTS_X
#define FRAME_MESH_X0        20   // MESH_MIN_X. Columns 22.2 apart: 20, 42.2 ... 197.8, 220
#define FRAME_MESH_X1       220
#define FRAME_MESH_Y0        20
#define FRAME_MESH_Y1       210
#define FRAME_SENSOR_MARGIN  20   // PROBING_MARGIN
#define FRAME_CORNERS       {{50, 50}, {190, 50}, {190, 180}, {50, 180}}  // front left, front right, back right, back left: nozzle and sensor reach them
#define FRAME_SCREW_PITCH    70   // 0.01 mm, M4. Can be changed on the page
#define FRAME_ZERO_X_PLUS     5   // 0.1 mm. How far "Set zero here" may go to plus before the head can touch the frame
#define FRAME_ZERO_MINUS    -20
#define FRAME_ZERO_Y_PLUS    20
#define FRAME_MAX_NOZZLE    240
#define FRAME_MAX_BED       115
#define FRAME_NAMES         {"Back left", "Back", "Back right", "Left", "Middle", "Right", "Front left", "Front", "Front right"}
