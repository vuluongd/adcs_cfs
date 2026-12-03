/************************************************************************
 * NASA Docket No. GSC-19,200-1, and identified as "cFS Draco"
 *
 * Copyright (c) 2023 United States Government as represented by the
 * Administrator of the National Aeronautics and Space Administration.
 * All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License"); you may
 * not use this file except in compliance with the License. You may obtain
 * a copy of the License at http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 ************************************************************************/

/**
 * @file
 *
 * Define Sample App Events IDs
 */

#ifndef ADCS_APP_EVENTS_H
#define ADCS_APP_EVENTS_H

#define ADCS_APP_RESERVED_EID      0
#define ADCS_APP_INIT_INF_EID      1
#define ADCS_APP_CC_ERR_EID        2
#define ADCS_APP_NOOP_INF_EID      3
#define ADCS_APP_RESET_INF_EID     4
#define ADCS_APP_MID_ERR_EID       5
#define ADCS_APP_CMD_LEN_ERR_EID   6
#define ADCS_APP_PIPE_ERR_EID      7
#define ADCS_APP_VALUE_INF_EID     8
#define ADCS_APP_CR_PIPE_ERR_EID   9
#define ADCS_APP_SUB_HK_ERR_EID    10
#define ADCS_APP_SUB_CMD_ERR_EID   11
#define ADCS_APP_TABLE_REG_ERR_EID 12
#define ADCS_APP_IMU_MALFORMED_EID 13
#define ADCS_APP_IMU_DATA_INF_EID  14
#define ADCS_APP_LIGHT_MALFORMED_EID 15
#define ADCS_APP_LIGHT_DATA_INF_EID  16
#define ADCS_APP_SUB_ERR_EID       17
#define ADCS_APP_CTRL_STATE_INF_EID 18
#define ADCS_APP_MODE_INF_EID      19
#define ADCS_APP_PARAM_INF_EID     20
#define ADCS_APP_PARAM_ERR_EID     21
#define ADCS_APP_WHEEL_MALFORMED_EID 22
#define ADCS_APP_WHEEL_TX_ERR_EID  23
#define ADCS_APP_ANGLE_INF_EID     24
#define ADCS_APP_ANGLE_ERR_EID     25
#define ADCS_APP_ANGLE_RESET_EID   26

#endif /* ADCS_APP_EVENTS_H */
