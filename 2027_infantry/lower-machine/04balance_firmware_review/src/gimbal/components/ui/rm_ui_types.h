#ifndef RM_UI_TYPES_H
#define RM_UI_TYPES_H

#include <stdint.h>

/* 客户端显示数据。保留旧成员拼写，既有调用点无需改名。 */
/* 删除操作 */
#define UI_Data_Del_NoOperate 0
#define UI_Data_Del_Layer 1
#define UI_Data_Del_ALL 2

/* 图形配置参数__图形操作 */
#define UI_Graph_ADD 1
#define UI_Graph_Change 2
#define UI_Graph_Del 3

/* 图形配置参数__图形类型 */
#define UI_Graph_Line 0      // 直线
#define UI_Graph_Rectangle 1 // 矩形
#define UI_Graph_Circle 2    // 整圆
#define UI_Graph_Ellipse 3   // 椭圆
#define UI_Graph_Arc 4       // 圆弧
#define UI_Graph_Float 5     // 浮点型
#define UI_Graph_Int 6       // 整形
#define UI_Graph_Char 7      // 字符型

/* 图形配置参数__图形颜色 */
#define UI_Color_Main 0 // 红蓝主色
#define UI_Color_Yellow 1
#define UI_Color_Green 2
#define UI_Color_Orange 3
#define UI_Color_Purplish_red 4 // 紫红色
#define UI_Color_Pink 5
#define UI_Color_Cyan 6 // 青色
#define UI_Color_Black 7
#define UI_Color_White 8

#pragma pack(push, 1)
typedef struct
{
    uint8_t graphic_name[3];
    uint32_t operate_tpye : 3;
    uint32_t graphic_tpye : 3;
    uint32_t layer : 4;
    uint32_t color : 4;
    uint32_t start_angle : 9;
    uint32_t end_angle : 9;
    uint32_t width : 10;
    uint32_t start_x : 11;
    uint32_t start_y : 11;
    float graph_Float; // 浮点数据
} Float_Data;

typedef struct
{
    uint8_t graphic_name[3];
    uint32_t operate_tpye : 3;
    uint32_t graphic_tpye : 3;
    uint32_t layer : 4;
    uint32_t color : 4;
    uint32_t start_angle : 9;
    uint32_t end_angle : 9;
    uint32_t width : 10;
    uint32_t start_x : 11;
    uint32_t start_y : 11;
    uint32_t radius : 10;
    uint32_t end_x : 11;
    uint32_t end_y : 11; // 图形数据
} Graph_Data;

typedef struct
{
    Graph_Data Graph_Control;
    uint8_t show_Data[30];
} String_Data; // 打印字符串数据
#pragma pack(pop)

_Static_assert(sizeof(Graph_Data) == 15, "Graph record size changed");
_Static_assert(sizeof(Float_Data) == 15, "Numeric record size changed");
_Static_assert(sizeof(String_Data) == 45, "Text record size changed");

#endif
