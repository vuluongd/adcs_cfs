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
 * \file
 *   This file contains the source code for the Sample App Ground Command-handling functions
 */

/*
** Include Files:
*/
#include "adcs_app.h"
#include "adcs_app_cmds.h"
#include "adcs_app_msgids.h"
#include "adcs_app_eventids.h"
#include "adcs_app_version.h"
#include "adcs_app_tbl.h"
#include "adcs_app_utils.h"
#include "adcs_app_msg.h"
#include "adcs_app_loop.h"
#include "adcs_app_control.h"

/* The sample_lib module provides the SAMPLE_Function() prototype */
#include "sample_lib.h"

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
/*                                                                            */
/*  Purpose:                                                                  */
/*         This function is triggered in response to a task telemetry request */
/*         from the housekeeping task. This function will gather the Apps     */
/*         telemetry, packetize it and send it to the housekeeping task via   */
/*         the software bus                                                   */
/* * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * *  * *  * * * * */
CFE_Status_t ADCS_APP_SendHkCmd(const ADCS_APP_SendHkCmd_t *Msg)
{
    int i;

    /*
    ** Get command execution counters...
    */
    ADCS_APP_Data.HkTlm.Payload.CommandErrorCounter = ADCS_APP_Data.CommandErrorCounter;
    ADCS_APP_Data.HkTlm.Payload.CommandCounter      = ADCS_APP_Data.CommandCounter;
    ADCS_APP_FillHk();

    /*
    ** Send housekeeping telemetry packet...
    */
    CFE_SB_TimeStampMsg(CFE_MSG_PTR(ADCS_APP_Data.HkTlm.TelemetryHeader));
    CFE_SB_TransmitMsg(CFE_MSG_PTR(ADCS_APP_Data.HkTlm.TelemetryHeader), true);

    /*
    ** Manage any pending table loads, validations, etc.
    */
    for (i = 0; i < ADCS_APP_PLATFORM_NUMBER_OF_TABLES; i++)
    {
        CFE_TBL_Manage(ADCS_APP_Data.TblHandles[i]);
    }

    return CFE_SUCCESS;
}

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
/*                                                                            */
/* SAMPLE NOOP commands                                                       */
/*                                                                            */
/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
CFE_Status_t ADCS_APP_NoopCmd(const ADCS_APP_NoopCmd_t *Msg)
{
    ADCS_APP_Data.CommandCounter++;

    CFE_EVS_SendEvent(ADCS_APP_NOOP_INF_EID,
                      CFE_EVS_EventType_INFORMATION,
                      "SAMPLE: NOOP command %s",
                      ADCS_APP_VERSION);

    return CFE_SUCCESS;
}

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
/*                                                                            */
/*  Purpose:                                                                  */
/*         This function resets all the global counter variables that are     */
/*         part of the task telemetry.                                        */
/*                                                                            */
/* * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * *  * *  * * * * */
CFE_Status_t ADCS_APP_ResetCountersCmd(const ADCS_APP_ResetCountersCmd_t *Msg)
{
    ADCS_APP_Data.CommandCounter      = 0;
    ADCS_APP_Data.CommandErrorCounter = 0;

    CFE_EVS_SendEvent(ADCS_APP_RESET_INF_EID, CFE_EVS_EventType_INFORMATION, "SAMPLE: RESET command");

    return CFE_SUCCESS;
}

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
/*                                                                            */
/*  Purpose:                                                                  */
/*         This function Process Ground Station Command                       */
/*                                                                            */
/* * * * * * * * * * * * * * * * * * * * * * * *  * * * * * * *  * *  * * * * */
CFE_Status_t ADCS_APP_ProcessCmd(const ADCS_APP_ProcessCmd_t *Msg)
{
    CFE_Status_t               Status;
    void                      *TblAddr;
    ADCS_APP_ExampleTable_t *TblPtr;
    const char                *TableName = "ADCS_APP.ExampleTable";

    /* Sample Use of Example Table */
    ADCS_APP_Data.CommandCounter++;
    Status = CFE_TBL_GetAddress(&TblAddr, ADCS_APP_Data.TblHandles[0]);
    if (Status < CFE_SUCCESS)
    {
        CFE_ES_WriteToSysLog("Sample App: Fail to get table address: 0x%08lx", (unsigned long)Status);
    }
    else
    {
        TblPtr = TblAddr;
        CFE_ES_WriteToSysLog("Sample App: Example Table Value 1: %d  Value 2: %d", TblPtr->Int1, TblPtr->Int2);

        ADCS_APP_GetCrc(TableName);

        Status = CFE_TBL_ReleaseAddress(ADCS_APP_Data.TblHandles[0]);
        if (Status != CFE_SUCCESS)
        {
            CFE_ES_WriteToSysLog("Sample App: Fail to release table address: 0x%08lx", (unsigned long)Status);
        }
        else
        {
            /* Invoke a function provided by ADCS_APP_LIB */
            SAMPLE_LIB_Function();
        }
    }

    return Status;
}

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
/*                                                                            */
/* A simple example command that displays a passed-in value                   */
/*                                                                            */
/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
CFE_Status_t ADCS_APP_DisplayParamCmd(const ADCS_APP_DisplayParamCmd_t *Msg)
{
    ADCS_APP_Data.CommandCounter++;
    CFE_EVS_SendEvent(ADCS_APP_VALUE_INF_EID,
                      CFE_EVS_EventType_INFORMATION,
                      "ADCS_APP: ValU32=%lu, ValI16=%d, ValStr=%s",
                      (unsigned long)Msg->Payload.ValU32,
                      (int)Msg->Payload.ValI16,
                      Msg->Payload.ValStr);

    return CFE_SUCCESS;
}

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
/* SET_MODE: 0 = DISABLED (stop wheel), 1 = TRACKING, 2 = ANGLE              */
/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
CFE_Status_t ADCS_APP_SetModeCmd(const ADCS_APP_SetModeCmd_t *Msg)
{
    if (!ADCS_APP_SetMode(Msg->Payload.Mode))
    {
        ADCS_APP_Data.CommandErrorCounter++;
        CFE_EVS_SendEvent(ADCS_APP_PARAM_ERR_EID, CFE_EVS_EventType_ERROR,
                          "ADCS: SET_MODE %lu rejected (0 = DISABLED, 1 = TRACKING, 2 = ANGLE)",
                          (unsigned long)Msg->Payload.Mode);
        return CFE_STATUS_RANGE_ERROR;
    }
    ADCS_APP_Data.CommandCounter++;
    CFE_EVS_SendEvent(ADCS_APP_MODE_INF_EID, CFE_EVS_EventType_INFORMATION, "ADCS: mode = %s",
                      Msg->Payload.Mode == 2u ? "ANGLE (holding position)"
                                              : (Msg->Payload.Mode ? "TRACKING" : "DISABLED"));
    return CFE_SUCCESS;
}

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
/* SET_TARGET_ANGLE: relative rotation from the current attitude, + = right   */
/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
CFE_Status_t ADCS_APP_SetTargetAngleCmd(const ADCS_APP_SetTargetAngleCmd_t *Msg)
{
    int rc = ADCS_APP_SetTargetAngle(Msg->Payload.AngleRad);

    if (rc != ADCS_APP_ANGLE_OK)
    {
        ADCS_APP_Data.CommandErrorCounter++;
        CFE_EVS_SendEvent(ADCS_APP_ANGLE_ERR_EID, CFE_EVS_EventType_ERROR,
                          rc == ADCS_APP_ANGLE_NO_IMU
                              ? "ADCS: SET_TARGET_ANGLE rejected, IMU not usable (calibrating / stale / invalid)"
                              : "ADCS: SET_TARGET_ANGLE rejected, angle must be finite and within +-180 deg");
        return CFE_STATUS_RANGE_ERROR;
    }
    ADCS_APP_Data.CommandCounter++;
    CFE_EVS_SendEvent(ADCS_APP_ANGLE_INF_EID, CFE_EVS_EventType_INFORMATION,
                      "ADCS: mode = ANGLE, rotate %.1f deg (+ = right) from current attitude",
                      (double)Msg->Payload.AngleRad * 57.2957795131);
    return CFE_SUCCESS;
}

/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
/* SET_PARAMS: Kp, omega limit, deadband, allow-simulated (validated first)   */
/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * **/
CFE_Status_t ADCS_APP_SetParamsCmd(const ADCS_APP_SetParamsCmd_t *Msg)
{
    ADCS_Ctrl_Params_t np = ADCS_APP_Data.Params;

    np.kp                = Msg->Payload.Kp;
    np.omega_limit_rad_s = Msg->Payload.OmegaLimit;
    np.deadband_rad      = Msg->Payload.DeadbandRad;

    if (!ADCS_Ctrl_ParamsValid(&np) || Msg->Payload.AllowSimulated > 1u)
    {
        ADCS_APP_Data.CommandErrorCounter++;
        CFE_EVS_SendEvent(ADCS_APP_PARAM_ERR_EID, CFE_EVS_EventType_ERROR,
                          "ADCS: SET_PARAMS rejected (Kp>=0, 0<limit<=%.0f rad/s, 0<=deadband<1.5 rad, sim 0/1)",
                          (double)ADCS_CTRL_ABS_MAX_LIMIT);
        return CFE_STATUS_RANGE_ERROR;
    }
    ADCS_APP_Data.Params         = np;
    ADCS_APP_Data.AllowSimulated = (uint8)Msg->Payload.AllowSimulated;
    ADCS_APP_Data.CommandCounter++;
    CFE_EVS_SendEvent(ADCS_APP_PARAM_INF_EID, CFE_EVS_EventType_INFORMATION,
                      "ADCS: Kp=%.2f limit=%.1f rad/s deadband=%.3f rad allow_sim=%u", (double)np.kp,
                      (double)np.omega_limit_rad_s, (double)np.deadband_rad, (unsigned int)ADCS_APP_Data.AllowSimulated);
    return CFE_SUCCESS;
}
