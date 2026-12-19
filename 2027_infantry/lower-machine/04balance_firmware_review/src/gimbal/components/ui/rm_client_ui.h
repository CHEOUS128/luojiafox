#ifndef RM_CLIENT_UI_H
#define RM_CLIENT_UI_H

#include "rm_ui_types.h"

/* 图形与文字 */
void Line_Draw(Graph_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
               uint32_t Graph_Color, uint32_t Graph_Width, uint32_t Start_x, uint32_t Start_y, uint32_t End_x,
               uint32_t End_y);
void Rectangle_Draw(Graph_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
                    uint32_t Graph_Color, uint32_t Graph_Width, uint32_t Start_x, uint32_t Start_y,
                    uint32_t End_x, uint32_t End_y);
void Circle_Draw(Graph_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
                 uint32_t Graph_Color, uint32_t Graph_Width, uint32_t Start_x, uint32_t Start_y,
                 uint32_t Graph_Radius);
void Arc_Draw(Graph_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
              uint32_t Graph_Color, uint32_t Graph_StartAngle, uint32_t Graph_EndAngle, uint32_t Graph_Width,
              uint32_t Start_x, uint32_t Start_y, uint32_t x_Length, uint32_t y_Length);
void Float_Draw(Float_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
                uint32_t Graph_Color, uint32_t Graph_Size, uint32_t Graph_Digit, uint32_t Graph_Width,
                uint32_t Start_x, uint32_t Start_y, float Graph_Float);
void Char_Draw(String_Data *image, char imagename[3], uint32_t Graph_Operate, uint32_t Graph_Layer,
               uint32_t Graph_Color, uint32_t Graph_Size, uint32_t Graph_Digit, uint32_t Graph_Width,
               uint32_t Start_x, uint32_t Start_y, char *Char_Data);

/* 客户端界面操作 */
void UI_Delete(uint8_t Del_Operate, uint8_t Del_Layer);
int UI_ReFresh(int cnt, ...);
int Char_ReFresh(String_Data string_Data);

/* 兼容旧接口，校验计算复用公共库。 */
unsigned char Get_CRC8_Check_Sum_UI(unsigned char *pchMessage, unsigned int dwLength, unsigned char ucCRC8);
uint16_t Get_CRC16_Check_Sum_UI(uint8_t *pchMessage, uint32_t dwLength, uint16_t wCRC);

#endif
