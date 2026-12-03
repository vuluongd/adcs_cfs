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
 *   Specification for the ADCS_APP command function codes
 *
 * @note
 *   This file should be strictly limited to the command/function code (CC)
 *   macro definitions.  Other definitions such as enums, typedefs, or other
 *   macros should be placed in the msgdefs.h or msg.h files.
 */
#ifndef ADCS_APP_FCNCODES_H
#define ADCS_APP_FCNCODES_H

#include "adcs_app_fcncode_values.h"

/************************************************************************
 * Macro Definitions
 ************************************************************************/

/*
** Sample App command codes
*/
#define ADCS_APP_NOOP_CC           ADCS_APP_CCVAL(NOOP)
#define ADCS_APP_RESET_COUNTERS_CC ADCS_APP_CCVAL(RESET_COUNTERS)
#define ADCS_APP_PROCESS_CC        ADCS_APP_CCVAL(PROCESS)
#define ADCS_APP_DISPLAY_PARAM_CC  ADCS_APP_CCVAL(DISPLAY_PARAM)
#define ADCS_APP_SET_MODE_CC       ADCS_APP_CCVAL(SET_MODE)
#define ADCS_APP_SET_PARAMS_CC     ADCS_APP_CCVAL(SET_PARAMS)
#define ADCS_APP_SET_TARGET_ANGLE_CC ADCS_APP_CCVAL(SET_TARGET_ANGLE)

#endif
