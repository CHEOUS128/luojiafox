#include "bsp_flash.h"
#include "main.h"
#include "string.h"

int8_t flash_erase_address(uint32_t address, uint16_t len)
{
    FLASH_EraseInitTypeDef flash_erase;
    uint32_t error;

    flash_erase.Sector = flash_sector_for_address(address);
    if (flash_erase.Sector >= FLASH_SECTOR_COUNT || len == 0 || len > FLASH_SECTOR_COUNT - flash_erase.Sector)
        return -1;
    flash_erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    flash_erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    flash_erase.NbSectors = len;

    if (HAL_FLASH_Unlock() != HAL_OK)
        return -1;
    const HAL_StatusTypeDef result = HAL_FLASHEx_Erase(&flash_erase, &error);
    HAL_FLASH_Lock();
    return result == HAL_OK ? 0 : -1;
}

/* end_address 是最后一个允许写入的字地址。越界请求在解锁前返回。 */
int8_t flash_write_range(uint32_t start_address, uint32_t end_address, const uint32_t *buf, uint32_t len)
{
    if (len == 0)
        return 0;
    if (!buf || start_address < ADDR_FLASH_SECTOR_0 || start_address >= FLASH_END_ADDR ||
        start_address % sizeof(uint32_t) != 0 || end_address < start_address ||
        len > (FLASH_END_ADDR - start_address) / sizeof(uint32_t) ||
        len - 1 > (end_address - start_address) / sizeof(uint32_t))
        return -1;

    if (HAL_FLASH_Unlock() != HAL_OK)
        return -1;

    int8_t status = 0;
    for (uint32_t i = 0; i < len; ++i)
    {
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, start_address + i * sizeof(uint32_t), buf[i]) != HAL_OK)
        {
            status = -1;
            break;
        }
    }
    HAL_FLASH_Lock();
    return status;
}

int8_t flash_write_single_address(uint32_t start_address, const uint32_t *buf, uint32_t len)
{
    return flash_write_range(start_address, flash_next_sector_address(start_address) - sizeof(uint32_t), buf,
                             len);
}

void flash_read(uint32_t address, uint32_t *buf, uint32_t len)
{
    memcpy(buf, (const void *)address, len * sizeof(uint32_t));
}

/* F407 的前四个扇区各为 16 KiB，后续扇区大小不同，统一从边界表查询。 */
static const uint32_t sector_start[] = {
    ADDR_FLASH_SECTOR_0,  ADDR_FLASH_SECTOR_1,  ADDR_FLASH_SECTOR_2, ADDR_FLASH_SECTOR_3, ADDR_FLASH_SECTOR_4,
    ADDR_FLASH_SECTOR_5,  ADDR_FLASH_SECTOR_6,  ADDR_FLASH_SECTOR_7, ADDR_FLASH_SECTOR_8, ADDR_FLASH_SECTOR_9,
    ADDR_FLASH_SECTOR_10, ADDR_FLASH_SECTOR_11, FLASH_END_ADDR,
};

uint32_t flash_sector_for_address(uint32_t address)
{
    for (uint32_t i = 0; i < FLASH_SECTOR_COUNT; ++i)
    {
        if (address >= sector_start[i] && address < sector_start[i + 1])
            return i;
    }
    return FLASH_SECTOR_COUNT;
}

uint32_t flash_next_sector_address(uint32_t address)
{
    const uint32_t sector = flash_sector_for_address(address);
    return sector < FLASH_SECTOR_COUNT ? sector_start[sector + 1] : FLASH_END_ADDR;
}
