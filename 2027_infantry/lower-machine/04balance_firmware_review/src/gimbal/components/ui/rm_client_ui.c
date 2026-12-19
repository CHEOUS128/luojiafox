/*************************************************************

RM自定义UI协议       基于RM2020学生串口通信协议V1.1

山东理工大学 齐奇战队 东东@Rjgawuie

**************************************************************/

#include "rm_client_ui.h"
#include "rm_ui_wire.h"
#include "crc8_crc16.h"
#include <stdarg.h>
#include "usart.h"

unsigned char UI_Seq; // 包序号

/* 串口驱动映射 */
void UI_SendByte(unsigned char ch)
{
    HAL_UART_Transmit(&huart6, &ch, sizeof(ch), 100);
    //  USART_SendData(USART3,ch);
    while (__HAL_UART_GET_FLAG(&huart6, UART_FLAG_TXE) == RESET)
        ;
    // while (USART_GetFlagStatus(USART3, USART_FLAG_TXE) == RESET);
}

/**
 * @brief 删除操作
 * 参数：Del_Operate  对应头文件删除操作
 * Del_Layer    要删除的层 取值0-9
 */
void UI_Delete(uint8_t Del_Operate, uint8_t Del_Layer)
{

    unsigned char *framepoint;   // 读写指针
    uint16_t frametail = 0xFFFF; // CRC16校验值
    int loop_control;            // For函数循环控制

    UI_Packhead framehead;
    UI_Data_Operate datahead;
    UI_Data_Delete del;

    framepoint = (unsigned char *)&framehead;

    framehead.SOF = UI_SOF;
    framehead.Data_Length = 8;
    framehead.Seq = UI_Seq;
    framehead.CRC8 = Get_CRC8_Check_Sum_UI(framepoint, 4, 0xFF);
    framehead.CMD_ID = UI_CMD_Robo_Exchange; // 填充包头数据

    datahead.Data_ID = UI_Data_ID_Draw1;
    datahead.Sender_ID = Robot_ID;
    datahead.Receiver_ID = Cilent_ID; // 填充操作数据

    del.Delete_Operate = Del_Operate;
    del.Layer = Del_Layer; // 控制信息

    frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(framehead), frametail);
    framepoint = (unsigned char *)&datahead;
    frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(datahead), frametail);
    framepoint = (unsigned char *)&del;
    frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(del), frametail); // CRC16校验值计算

    framepoint = (unsigned char *)&framehead;
    for (loop_control = 0; loop_control < sizeof(framehead); loop_control++)
    {
        UI_SendByte(*framepoint);
        framepoint++;
    }
    framepoint = (unsigned char *)&datahead;
    for (loop_control = 0; loop_control < sizeof(datahead); loop_control++)
    {
        UI_SendByte(*framepoint);
        framepoint++;
    }
    framepoint = (unsigned char *)&del;
    for (loop_control = 0; loop_control < sizeof(del); loop_control++)
    {
        UI_SendByte(*framepoint);
        framepoint++;
    } // 发送所有帧
    framepoint = (unsigned char *)&frametail;
    for (loop_control = 0; loop_control < sizeof(frametail); loop_control++)
    {
        UI_SendByte(*framepoint);
        framepoint++; // 发送CRC16校验值
    }

    UI_Seq++; // 包序号+1
}

/**
 * @brief 绘制直线
 * 参数：*image Graph_Data类型变量指针，用于存放图形数据
 * imagename[3]   图片名称，用于标识更改
 * Graph_Operate   图片操作，见头文件
 * Graph_Layer    图层0-9
 * Graph_Color    图形颜色
 * Graph_Width    图形线宽
 * Start_x、Start_x    开始坐标
 * End_x、End_y   结束坐标
 */
void Line_Draw(Graph_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
               uint32_t Graph_Color, uint32_t Graph_Width, uint32_t Start_x, uint32_t Start_y, uint32_t End_x,
               uint32_t End_y)
{
    int i;
    for (i = 0; i < 3 && imagename[i] != '\0'; i++)
        image->graphic_name[2 - i] = imagename[i];
    image->operate_tpye = Graph_Operate;
    image->layer = Graph_Layer;
    image->color = Graph_Color;
    image->width = Graph_Width;
    image->start_x = Start_x;
    image->start_y = Start_y;
    image->end_x = End_x;
    image->end_y = End_y;
}

/**
 * @brief 绘制矩形
 * 参数：*image Graph_Data类型变量指针，用于存放图形数据
 * imagename[3]   图片名称，用于标识更改
 * Graph_Operate   图片操作，见头文件
 * Graph_Layer    图层0-9
 * Graph_Color    图形颜色
 * Graph_Width    图形线宽
 * Start_x、Start_x    开始坐标
 * End_x、End_y   结束坐标（对顶角坐标）
 */
void Rectangle_Draw(Graph_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
                    uint32_t Graph_Color, uint32_t Graph_Width, uint32_t Start_x, uint32_t Start_y,
                    uint32_t End_x, uint32_t End_y)
{
    int i;
    for (i = 0; i < 3 && imagename[i] != '\0'; i++)
        image->graphic_name[2 - i] = imagename[i];
    image->graphic_tpye = UI_Graph_Rectangle;
    image->operate_tpye = Graph_Operate;
    image->layer = Graph_Layer;
    image->color = Graph_Color;
    image->width = Graph_Width;
    image->start_x = Start_x;
    image->start_y = Start_y;
    image->end_x = End_x;
    image->end_y = End_y;
}

/**
 * @brief 绘制整圆
 * 参数：*image Graph_Data类型变量指针，用于存放图形数据
 * imagename[3]   图片名称，用于标识更改
 * Graph_Operate   图片操作，见头文件
 * Graph_Layer    图层0-9
 * Graph_Color    图形颜色
 * Graph_Width    图形线宽
 * Start_x、Start_x    圆心坐标
 * Graph_Radius  图形半径
 */
void Circle_Draw(Graph_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
                 uint32_t Graph_Color, uint32_t Graph_Width, uint32_t Start_x, uint32_t Start_y,
                 uint32_t Graph_Radius)
{
    int i;
    for (i = 0; i < 3 && imagename[i] != '\0'; i++)
        image->graphic_name[2 - i] = imagename[i];
    image->graphic_tpye = UI_Graph_Circle;
    image->operate_tpye = Graph_Operate;
    image->layer = Graph_Layer;
    image->color = Graph_Color;
    image->width = Graph_Width;
    image->start_x = Start_x;
    image->start_y = Start_y;
    image->radius = Graph_Radius;
}

/**
 * @brief 绘制圆弧
 * 参数：*image Graph_Data类型变量指针，用于存放图形数据
 * imagename[3]   图片名称，用于标识更改
 * Graph_Operate   图片操作，见头文件
 * Graph_Layer    图层0-9
 * Graph_Color    图形颜色
 * Graph_Width    图形线宽
 * Graph_StartAngle,Graph_EndAngle    开始，终止角度
 * Start_y,Start_y    圆心坐标
 * x_Length,y_Length   x,y方向上轴长，参考椭圆
 */
void Arc_Draw(Graph_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
              uint32_t Graph_Color, uint32_t Graph_StartAngle, uint32_t Graph_EndAngle, uint32_t Graph_Width,
              uint32_t Start_x, uint32_t Start_y, uint32_t x_Length, uint32_t y_Length)
{
    int i;

    for (i = 0; i < 3 && imagename[i] != '\0'; i++)
        image->graphic_name[2 - i] = imagename[i];
    image->graphic_tpye = UI_Graph_Arc;
    image->operate_tpye = Graph_Operate;
    image->layer = Graph_Layer;
    image->color = Graph_Color;
    image->width = Graph_Width;
    image->start_x = Start_x;
    image->start_y = Start_y;
    image->start_angle = Graph_StartAngle;
    image->end_angle = Graph_EndAngle;
    image->end_x = x_Length;
    image->end_y = y_Length;
}

/**
 * @brief 绘制浮点型数据
 * 参数：*image Graph_Data类型变量指针，用于存放图形数据
 * imagename[3]   图片名称，用于标识更改
 * Graph_Operate   图片操作，见头文件
 * Graph_Layer    图层0-9
 * Graph_Color    图形颜色
 * Graph_Width    图形线宽
 * Graph_Size     字号
 * Graph_Digit    小数位数
 * Start_x、Start_x    开始坐标
 * Graph_Float   要显示的变量
 */
void Float_Draw(Float_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
                uint32_t Graph_Color, uint32_t Graph_Size, uint32_t Graph_Digit, uint32_t Graph_Width,
                uint32_t Start_x, uint32_t Start_y, float Graph_Float)
{
    int i;

    for (i = 0; i < 3 && imagename[i] != '\0'; i++)
        image->graphic_name[2 - i] = imagename[i];
    image->graphic_tpye = UI_Graph_Float;
    image->operate_tpye = Graph_Operate;
    image->layer = Graph_Layer;
    image->color = Graph_Color;
    image->width = Graph_Width;
    image->start_x = Start_x;
    image->start_y = Start_y;
    image->start_angle = Graph_Size;
    image->end_angle = Graph_Digit;
    image->graph_Float = Graph_Float;
}

/**
 * @brief 绘制字符型数据
 * 参数：*image Graph_Data类型变量指针，用于存放图形数据
 * imagename[3]   图片名称，用于标识更改
 * Graph_Operate   图片操作，见头文件
 * Graph_Layer    图层0-9
 * Graph_Color    图形颜色
 * Graph_Width    图形线宽
 * Graph_Size     字号
 * Graph_Digit    字符个数
 * Start_x、Start_x    开始坐标
 * *Char_Data          待发送字符串开始地址
 */
void Char_Draw(String_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
               uint32_t Graph_Color, uint32_t Graph_Size, uint32_t Graph_Digit, uint32_t Graph_Width,
               uint32_t Start_x, uint32_t Start_y, char *Char_Data)
{
    int i;

    for (i = 0; i < 3 && imagename[i] != '\0'; i++)
        image->Graph_Control.graphic_name[2 - i] = imagename[i];
    image->Graph_Control.graphic_tpye = UI_Graph_Char;
    image->Graph_Control.operate_tpye = Graph_Operate;
    image->Graph_Control.layer = Graph_Layer;
    image->Graph_Control.color = Graph_Color;
    image->Graph_Control.width = Graph_Width;
    image->Graph_Control.start_x = Start_x;
    image->Graph_Control.start_y = Start_y;
    image->Graph_Control.start_angle = Graph_Size;
    image->Graph_Control.end_angle = Graph_Digit;

    for (i = 0; i < Graph_Digit; i++)
    {
        image->show_Data[i] = *Char_Data;
        Char_Data++;
    }
}

/**
 * @brief UI推送函数（使更改生效）
 * 参数： cnt   图形个数
 * ...   图形变量参数
 * Tips：：该函数只能推送1，2，5，7个图形，其他数目协议未涉及
 */
int UI_ReFresh(int cnt, ...)
{
    int i, n;
    Graph_Data imageData;
    unsigned char *framepoint;   // 读写指针
    uint16_t frametail = 0xFFFF; // CRC16校验值

    UI_Packhead framehead;
    UI_Data_Operate datahead;

    va_list ap;
    va_start(ap, cnt);

    framepoint = (unsigned char *)&framehead;
    framehead.SOF = UI_SOF;
    framehead.Data_Length = 6 + cnt * 15;
    framehead.Seq = UI_Seq;
    framehead.CRC8 = Get_CRC8_Check_Sum_UI(framepoint, 4, 0xFF);
    framehead.CMD_ID = UI_CMD_Robo_Exchange; // 填充包头数据

    switch (cnt)
    {
    case 1:
        datahead.Data_ID = UI_Data_ID_Draw1;
        break;
    case 2:
        datahead.Data_ID = UI_Data_ID_Draw2;
        break;
    case 5:
        datahead.Data_ID = UI_Data_ID_Draw5;
        break;
    case 7:
        datahead.Data_ID = UI_Data_ID_Draw7;
        break;
    default:
        return (-1);
    }
    datahead.Sender_ID = Robot_ID;
    datahead.Receiver_ID = Cilent_ID; // 填充操作数据

    framepoint = (unsigned char *)&framehead;
    frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(framehead), frametail);
    framepoint = (unsigned char *)&datahead;
    frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(datahead), frametail); // CRC16校验值计算（部分）

    framepoint = (unsigned char *)&framehead;
    for (i = 0; i < sizeof(framehead); i++)
    {
        UI_SendByte(*framepoint);
        framepoint++;
    }
    framepoint = (unsigned char *)&datahead;
    for (i = 0; i < sizeof(datahead); i++)
    {
        UI_SendByte(*framepoint);
        framepoint++;
    }

    for (i = 0; i < cnt; i++)
    {
        imageData = va_arg(ap, Graph_Data);

        framepoint = (unsigned char *)&imageData;
        frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(imageData), frametail); // CRC16校验

        for (n = 0; n < sizeof(imageData); n++)
        {
            UI_SendByte(*framepoint);
            framepoint++;
        } // 发送图片帧
    }
    framepoint = (unsigned char *)&frametail;
    for (i = 0; i < sizeof(frametail); i++)
    {
        UI_SendByte(*framepoint);
        framepoint++; // 发送CRC16校验值
    }

    va_end(ap);

    UI_Seq++; // 包序号+1
    return 0;
}

/**
 * @brief UI推送字符（使更改生效）
 * 参数： cnt   图形个数
 * ...   图形变量参数
 * Tips：：该函数只能推送1，2，5，7个图形，其他数目协议未涉及
 */
int Char_ReFresh(String_Data string_Data)
{
    int i;
    String_Data imageData;
    unsigned char *framepoint;   // 读写指针
    uint16_t frametail = 0xFFFF; // CRC16校验值

    UI_Packhead framehead;
    UI_Data_Operate datahead;
    imageData = string_Data;

    framepoint = (unsigned char *)&framehead;
    framehead.SOF = UI_SOF;
    framehead.Data_Length = 6 + 45;
    framehead.Seq = UI_Seq;
    framehead.CRC8 = Get_CRC8_Check_Sum_UI(framepoint, 4, 0xFF);
    framehead.CMD_ID = UI_CMD_Robo_Exchange; // 填充包头数据

    datahead.Data_ID = UI_Data_ID_Draw1;

    datahead.Sender_ID = Robot_ID;
    datahead.Receiver_ID = Cilent_ID; // 填充操作数据

    framepoint = (unsigned char *)&framehead;
    frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(framehead), frametail);
    framepoint = (unsigned char *)&datahead;
    frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(datahead), frametail);
    framepoint = (unsigned char *)&imageData;
    frametail = Get_CRC16_Check_Sum_UI(framepoint, sizeof(imageData),
                                       frametail); // CRC16校验   //CRC16校验值计算（部分）

    framepoint = (unsigned char *)&framehead;
    for (i = 0; i < sizeof(framehead); i++)
    {
        UI_SendByte(*framepoint);
        framepoint++;
    }
    framepoint = (unsigned char *)&datahead;
    for (i = 0; i < sizeof(datahead); i++)
    {
        UI_SendByte(*framepoint);
        framepoint++;
    } // 发送操作数据
    framepoint = (unsigned char *)&imageData;
    for (i = 0; i < sizeof(imageData); i++)
    {
        UI_SendByte(*framepoint);
        framepoint++;
    } // 发送图片帧

    framepoint = (unsigned char *)&frametail;
    for (i = 0; i < sizeof(frametail); i++)
    {
        UI_SendByte(*framepoint);
        framepoint++; // 发送CRC16校验值
    }

    UI_Seq++; // 包序号+1
    return 0;
}

/* 旧名称只做接口兼容，查表数据与实现由 common 维护。 */
unsigned char Get_CRC8_Check_Sum_UI(unsigned char *data, unsigned int length, unsigned char seed)
{
    return get_CRC8_check_sum(data, length, seed);
}

uint16_t Get_CRC16_Check_Sum_UI(uint8_t *data, uint32_t length, uint16_t seed)
{
    return get_CRC16_check_sum(data, length, seed);
}
