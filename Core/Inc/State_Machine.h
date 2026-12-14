/*
 * State_Machine.h
 *
 *  Created on: 22 de out. de 2026
 *      Author: padil
 */

#ifndef INC_STATE_MACHINE_H_
#define INC_STATE_MACHINE_H_

#include "main.h"
/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */
typedef enum {
    STATE_INIT,
    STATE_IDLE,
    STATE_PRECHARGE,
    STATE_RUN,
    STATE_FAULT
} State_t;

//Error codes
typedef enum{
    ERROR_NONE = 0,
    ERROR_BAT_SENSING_OFF = 1,
    ERROR_DC_CONNECT_OFF = 2,
    ERROR_AIR_ACT_SEQUENCE = 3,
    ERROR_PLAUSIBILITY = 4,
    ERROR_PRECHARGE_START = 5,
    ERROR_PRECHARGE_TIMEOUT = 6
    } ErrorCode_t;
/* USER CODE END ET */

    State_t run_machine();
static inline uint8_t check_errors(uint8_t* errors, uint8_t i);


#endif /* INC_STATE_MACHINE_H_ */
