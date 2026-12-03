#define ADCS_APP_NOOP_CC            0
#define ADCS_APP_RESET_COUNTERS_CC  1
#define ADCS_APP_SET_MODE_CC        4
#define ADCS_APP_SET_PARAMS_CC      5
#define ADCS_APP_SET_TARGET_ANGLE_CC 6

typedef struct
{
    uint8   CmdHeader[CFE_SB_CMD_HDR_SIZE];
    uint32  Mode;            /* 0 = DISABLED, 1 = TRACKING, 2 = ANGLE */
} ADCS_APP_SetMode_t;

typedef struct
{
    uint8   CmdHeader[CFE_SB_CMD_HDR_SIZE];
    float   Kp;              /* rad/s per rad */
    float   OmegaLimit;      /* rad/s, 0 < x <= 300 */
    float   DeadbandRad;     /* rad */
    uint32  AllowSimulated;  /* 0 / 1 */
} ADCS_APP_SetParams_t;

typedef struct
{
    uint8   CmdHeader[CFE_SB_CMD_HDR_SIZE];
    float   AngleRad;        /* rad, tuong doi tu vi tri hien tai, + = phai, |x| <= 3.1416 */
} ADCS_APP_SetTargetAngle_t;
