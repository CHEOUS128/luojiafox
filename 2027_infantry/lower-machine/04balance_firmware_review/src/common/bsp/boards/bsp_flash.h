#ifndef BSP_FLASH_H
#define BSP_FLASH_H
#include "firmware_types.h"

/* Base address of the Flash sectors */
#define ADDR_FLASH_SECTOR_0 ((uint32_t)0x08000000)  /* Base address of Sector 0, 16 Kbytes   */
#define ADDR_FLASH_SECTOR_1 ((uint32_t)0x08004000)  /* Base address of Sector 1, 16 Kbytes   */
#define ADDR_FLASH_SECTOR_2 ((uint32_t)0x08008000)  /* Base address of Sector 2, 16 Kbytes   */
#define ADDR_FLASH_SECTOR_3 ((uint32_t)0x0800C000)  /* Base address of Sector 3, 16 Kbytes   */
#define ADDR_FLASH_SECTOR_4 ((uint32_t)0x08010000)  /* Base address of Sector 4, 64 Kbytes   */
#define ADDR_FLASH_SECTOR_5 ((uint32_t)0x08020000)  /* Base address of Sector 5, 128 Kbytes  */
#define ADDR_FLASH_SECTOR_6 ((uint32_t)0x08040000)  /* Base address of Sector 6, 128 Kbytes  */
#define ADDR_FLASH_SECTOR_7 ((uint32_t)0x08060000)  /* Base address of Sector 7, 128 Kbytes  */
#define ADDR_FLASH_SECTOR_8 ((uint32_t)0x08080000)  /* Base address of Sector 8, 128 Kbytes  */
#define ADDR_FLASH_SECTOR_9 ((uint32_t)0x080A0000)  /* Base address of Sector 9, 128 Kbytes  */
#define ADDR_FLASH_SECTOR_10 ((uint32_t)0x080C0000) /* Base address of Sector 10, 128 Kbytes */
#define ADDR_FLASH_SECTOR_11 ((uint32_t)0x080E0000) /* Base address of Sector 11, 128 Kbytes */

#define FLASH_END_ADDR ((uint32_t)0x08100000) /* 末尾开区间 */
#define FLASH_SECTOR_COUNT 12u

/* 擦除成功返回 0，失败返回 -1。擦除长度按扇区计，读写长度按 32 位字计。 */
int8_t flash_erase_address(uint32_t address, uint16_t len);
void flash_read(uint32_t address, uint32_t *buf, uint32_t len);

/* 写入成功返回 0，非法范围或编程失败返回 -1。end_address 包含在范围内。 */
int8_t flash_write_single_address(uint32_t start_address, const uint32_t *buf, uint32_t len);
int8_t flash_write_range(uint32_t start_address, uint32_t end_address, const uint32_t *buf, uint32_t len);

/* 地址越界时分别返回 FLASH_SECTOR_COUNT 和 FLASH_END_ADDR。 */
uint32_t flash_sector_for_address(uint32_t address);
uint32_t flash_next_sector_address(uint32_t address);

#endif
