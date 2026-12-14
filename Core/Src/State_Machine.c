/*
 * State_Machine.C
 *
 *  Created on: 22 de out. de 2026
 *      Author: padil
 */

#include "State_Machine.h"
#include "CAN.h"
// External variables
extern State_t current_state;
extern volatile InputSignals input_signals;

static inline uint8_t check_errors(uint8_t *errors, uint8_t i) {
	if (input_signals.air_plausibility == 0) {
		errors[i++] = ERROR_PLAUSIBILITY; // Set error for plausibility
	}
	if (input_signals.bat_sensing <= BAT_SENSING_THRESHOLD) {
		// Handle bat_sensing off
		errors[i++] = ERROR_BAT_SENSING_OFF; // Set error for bat_sensing off
	}
	if (input_signals.dc_connect == 0) {
		// Handle dc_connect off
		errors[i++] = ERROR_DC_CONNECT_OFF; // Set error for dc_connect off
	}

}

State_t run_machine() {

	uint8_t temp_error[5] = { 0 };
	uint8_t i = 0;
	switch (current_state) {
	// ESTADO INICIAL
	case STATE_INIT:

		if ((input_signals.airPlus_state == 1)
				|| (input_signals.airMinus_state == 1)) {
			temp_error[i++] = ERROR_AIR_ACT_SEQUENCE; // Set error for air_sequence
		}

		i += check_errors(temp_error, i);

		if (i > 0) {
			HAL_GPIO_WritePin(UC_FAULT_GPIO_Port, UC_FAULT_Pin, GPIO_PIN_SET); // Set UC_FAULT pin high
			current_state = STATE_FAULT; // Transition to FAULT state
			CAN_SendError(temp_error, i);

			break;
		}
		current_state = STATE_IDLE; // Transition to IDLE state
		break;

	case STATE_IDLE:
		if ((input_signals.airPlus_state == 1)
				|| (input_signals.airMinus_state == 1)) {
			temp_error[i++] = ERROR_AIR_ACT_SEQUENCE; // Set error for air_sequence
		}

		i += check_errors(temp_error, i);


		if (i > 0) {
			HAL_GPIO_WritePin(UC_FAULT_GPIO_Port, UC_FAULT_Pin, GPIO_PIN_SET); // Set UC_FAULT pin high
			current_state = STATE_FAULT; // Transition to FAULT state
			CAN_SendError(temp_error, i);
			break;
		}

		if ((input_signals.safety_ok == 1)
				&& (input_signals.bus_charged == 0)) { //Tirar esse buscharged {
			current_state = STATE_PRECHARGE; // Transition to PRECHARGE state
		}
		break;

	case STATE_PRECHARGE:

		if ((input_signals.airPlus_state == 1)
				|| (input_signals.airMinus_state == 0)) {
			temp_error[i++] = ERROR_AIR_ACT_SEQUENCE; // Set error for air_sequence
		}

		if (input_signals.precharge_error == 1) {
			temp_error[i++] = ERROR_PRECHARGE_START; // Set error for precharge error
		} else if (input_signals.precharge_error == 2) {
			temp_error[i++] = ERROR_PRECHARGE_TIMEOUT; // Set error for precharge timeout
		}

		i += check_errors(temp_error, i);

		if (i > 0) {
			HAL_GPIO_WritePin(UC_FAULT_GPIO_Port, UC_FAULT_Pin, GPIO_PIN_SET); // Set UC_FAULT pin high
			current_state = STATE_FAULT; // Transition to FAULT state
			CAN_SendError(temp_error, i);
			break;
		}

		if ((input_signals.safety_ok == 0)) {
			current_state = STATE_IDLE; // Transition back to IDLE state
		} else if (input_signals.safety_ok == 1
				&& input_signals.bus_charged == 1
				&& input_signals.precharge_error == 0) {
			current_state = STATE_RUN; // Transition to RUN state
		} else {

			current_state = STATE_PRECHARGE; // Remain in PRECHARGE state
		}
		break;
	case STATE_RUN:

		i += check_errors(temp_error, i);


		if (i > 0) {
			current_state = STATE_FAULT; // Transition to FAULT state
			CAN_SendError(temp_error, i);
			break;
		}

		if ((input_signals.safety_ok == 0)
				|| (input_signals.bus_charged == 0)) {
			current_state = STATE_IDLE; // Transition back to IDLE state
		} else {
			current_state = STATE_RUN; // Remain in RUN state
		}
		break;
	}
	CAN_SendState(current_state);
	return current_state;
}
