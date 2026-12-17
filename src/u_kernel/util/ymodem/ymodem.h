#ifndef YMODEM_H
#define YMODEM_H

#include <u_kernel/util/u_ctypes.h>

#define YMODEM_MAX_RETRIES (30)
#define YMODEM_SOH_TIMEOUT (500)
#define YMODEM_STX_TIMEOUT (2000)
#define YMODEM_TIMEOUT (2000)

// ymodem commands
#define YMODEM_SOH (0x01)
#define YMODEM_STX (0x02)
#define YMODEM_EOT (0x04)
#define YMODEM_ACK (0x06)
#define YMODEM_NAK (0x15)
#define YMODEM_CAN (0x18)
#define YMODEM_C   (0x43)
#define YMODEM_EOF (0x1A)
#define YMODEM_ETB (0x17)

uint8_t uart_ymodem_recv_file(uint64_t timeout_ms);

#endif