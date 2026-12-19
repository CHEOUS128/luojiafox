#ifndef RM_UI_WIRE_H
#define RM_UI_WIRE_H

#include <stdint.h>

/* 客户端封装内部使用，界面数据模型无须依赖这些定义。 */
#define Robot_ID UI_Data_RobotID_BStandard3
#define Cilent_ID UI_Data_CilentID_BStandard3 // 机器人角色设置

/* 开始标志 */
#define UI_SOF 0xA5

/* CMD_ID数据 */
#define UI_CMD_Robo_Exchange 0x0301

/* 内容ID数据 */
#define UI_Data_ID_Del 0x100
#define UI_Data_ID_Draw1 0x101
#define UI_Data_ID_Draw2 0x102
#define UI_Data_ID_Draw5 0x103
#define UI_Data_ID_Draw7 0x104
#define UI_Data_ID_DrawChar 0x110

/* 红方机器人ID */
#define UI_Data_RobotID_RHero 1
#define UI_Data_RobotID_REngineer 2
#define UI_Data_RobotID_RStandard1 3
#define UI_Data_RobotID_RStandard2 4
#define UI_Data_RobotID_RStandard3 5
#define UI_Data_RobotID_RAerial 6
#define UI_Data_RobotID_RSentry 7
#define UI_Data_RobotID_RRadar 9

/* 蓝方机器人ID */
#define UI_Data_RobotID_BHero 101
#define UI_Data_RobotID_BEngineer 102
#define UI_Data_RobotID_BStandard1 103
#define UI_Data_RobotID_BStandard2 104
#define UI_Data_RobotID_BStandard3 105
#define UI_Data_RobotID_BAerial 106
#define UI_Data_RobotID_BSentry 107
#define UI_Data_RobotID_BRadar 109

/* 红方操作手ID */
#define UI_Data_CilentID_RHero 0x0101
#define UI_Data_CilentID_REngineer 0x0102
#define UI_Data_CilentID_RStandard1 0x0103
#define UI_Data_CilentID_RStandard2 0x0104
#define UI_Data_CilentID_RStandard3 0x0105
#define UI_Data_CilentID_RAerial 0x0106

/* 蓝方操作手ID */
#define UI_Data_CilentID_BHero 0x0165
#define UI_Data_CilentID_BEngineer 0x0166
#define UI_Data_CilentID_BStandard1 0x0167
#define UI_Data_CilentID_BStandard2 0x0168
#define UI_Data_CilentID_BStandard3 0x0169
#define UI_Data_CilentID_BAerial 0x016A

#pragma pack(push, 1)
typedef struct
{
    uint8_t SOF;          // 起始字节,固定0xA5
    uint16_t Data_Length; // 帧数据长度
    uint8_t Seq;          // 包序号
    uint8_t CRC8;         // CRC8校验值
    uint16_t CMD_ID;      // 命令ID
} UI_Packhead;            // 帧头

typedef struct
{
    uint16_t Data_ID;     // 内容ID
    uint16_t Sender_ID;   // 发送者ID
    uint16_t Receiver_ID; // 接收者ID
} UI_Data_Operate;        // 操作定义帧

typedef struct
{
    uint8_t Delete_Operate; // 删除操作
    uint8_t Layer;          // 删除图层
} UI_Data_Delete;           // 删除图层帧
#pragma pack(pop)

_Static_assert(sizeof(UI_Packhead) == 7, "UI header size changed");
_Static_assert(sizeof(UI_Data_Operate) == 6, "UI operation size changed");
_Static_assert(sizeof(UI_Data_Delete) == 2, "UI deletion size changed");

#endif
