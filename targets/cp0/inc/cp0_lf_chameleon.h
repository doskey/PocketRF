#pragma once
/* Chameleon Ultra / Lite USB protocol constants (firmware 2.2+), from
 * RfidResearchGroup/ChameleonUltra firmware/application/src/data_cmd.h and
 * software/script/chameleon_enum.py. */

#define CHAMELEON_USB_VID 0x6868
#define CHAMELEON_USB_PID 0x8686

#define CHAMELEON_SOF      0x11
#define CHAMELEON_MAX_DATA 4096

/* commands */
#define CHAMELEON_CMD_GET_APP_VERSION       1000
#define CHAMELEON_CMD_CHANGE_DEVICE_MODE    1001
#define CHAMELEON_CMD_GET_DEVICE_MODE       1002
#define CHAMELEON_CMD_SET_ACTIVE_SLOT       1003
#define CHAMELEON_CMD_SET_SLOT_TAG_TYPE     1004
#define CHAMELEON_CMD_SET_SLOT_ENABLE       1006
#define CHAMELEON_CMD_GET_ACTIVE_SLOT       1018
#define CHAMELEON_CMD_GET_SLOT_INFO         1019
#define CHAMELEON_CMD_GET_ENABLED_SLOTS     1023
#define CHAMELEON_CMD_DELETE_SLOT_SENSE     1024
#define CHAMELEON_CMD_GET_DEVICE_MODEL      1033
#define CHAMELEON_CMD_EM410X_SCAN           3000
#define CHAMELEON_CMD_HIDPROX_SCAN          3002
#define CHAMELEON_CMD_VIKING_SCAN           3004
#define CHAMELEON_CMD_IOPROX_SCAN           3010
#define CHAMELEON_CMD_IOPROX_COMPOSE_ID     3013
#define CHAMELEON_CMD_PAC_SCAN              3014
#define CHAMELEON_CMD_LF_T55XX_WRITE        3016
#define CHAMELEON_CMD_JABLOTRON_SCAN        3019
#define CHAMELEON_CMD_EM410X_SET_EMU_ID     5000
#define CHAMELEON_CMD_HIDPROX_SET_EMU_ID    5002
#define CHAMELEON_CMD_VIKING_SET_EMU_ID     5004
#define CHAMELEON_CMD_PAC_SET_EMU_ID        5006
#define CHAMELEON_CMD_IOPROX_SET_EMU_ID     5008
#define CHAMELEON_CMD_JABLOTRON_SET_EMU_ID  5010
#define CHAMELEON_CMD_IDTECK_SET_EMU_ID     5012
#define CHAMELEON_CMD_PARADOX_SET_EMU_ID    5014
/* every *_GET_EMU_ID is its *_SET_EMU_ID + 1 */

/* status */
#define CHAMELEON_STATUS_LF_TAG_OK       0x40
#define CHAMELEON_STATUS_LF_TAG_NO_FOUND 0x41
#define CHAMELEON_STATUS_DEVICE_MODE_ERR 0x66
#define CHAMELEON_STATUS_SUCCESS         0x68

/* tag types (TagSpecificType) */
#define CHAMELEON_TAG_EM410X          100
#define CHAMELEON_TAG_EM410X_16       101
#define CHAMELEON_TAG_EM410X_32       102
#define CHAMELEON_TAG_EM410X_64       103
#define CHAMELEON_TAG_EM410X_ELECTRA  104
#define CHAMELEON_TAG_PAC             150
#define CHAMELEON_TAG_VIKING          170
#define CHAMELEON_TAG_JABLOTRON       180
#define CHAMELEON_TAG_HIDPROX         200
#define CHAMELEON_TAG_IOPROX          201
#define CHAMELEON_TAG_PARADOX         203
#define CHAMELEON_TAG_IDTECK          310

#define CHAMELEON_SENSE_LF 1

#define CHAMELEON_HID_FORMAT_H10301 1

#define CHAMELEON_MODEL_ULTRA 0
#define CHAMELEON_MODEL_LITE  1

/* PocketRF emulates from this slot (slot 8 in the Chameleon apps). Nothing is
 * saved to the Chameleon's flash; it keeps its own slots after a restart. */
#define CHAMELEON_EMU_SLOT 7
