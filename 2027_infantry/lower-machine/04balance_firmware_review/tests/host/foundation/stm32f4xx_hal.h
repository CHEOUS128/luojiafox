/* 仅在默认堆适配层的主机测试中使用。 */
#pragma once
extern unsigned long test_interrupt_mask;
#define __get_PRIMASK() (test_interrupt_mask)
#define __disable_irq() (test_interrupt_mask = 1)
#define __set_PRIMASK(value) (test_interrupt_mask = (value))
