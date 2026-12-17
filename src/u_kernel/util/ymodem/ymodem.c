#include <u_kernel/util/ymodem/ymodem.h>

#include <u_kernel/drivers/uart/u_uart.h>
#include <u_kernel/timer/u_timer.h>
#include <u_kernel/memory/u_memory.h>
#include <u_kernel/util/u_cstr_util.h>
#include <u_kernel/filesystem/vfs/vfs.h>

uint16_t crc16_xmodem(const uint8_t* data, size_t len)
{
    uint16_t crc = 0x0000;

    while (len--)
    {
        crc ^= (uint16_t)(*data++) << 8;

        for (uint8_t i = 0; i < 8; i++)
        {
            if (crc & 0x8000){
                crc = (crc << 1) ^ 0x1021;
            }else{
                crc <<= 1;
            }
        }
    }

    return crc;
}

typedef struct{
    uint8_t block_number;
    uint8_t block_number_bit_reverse;
    // data 128 bytes or 1024 bytes
    uint16_t crc16;
}ymodem_SOH_STX;


bool ymodem_recv_SOH(uint64_t timeout_ms, uint8_t* data, uint8_t expected_packet_id){
    time_point start = get_now();
    size_t received = 0;
    int crc_error_count = 0;
    bool crc_error = false;
    ymodem_SOH_STX soh;
    while (true){

        if(uart_available()){
            if(crc_error){
                if(uart_read() != YMODEM_SOH){
                    uart_send(YMODEM_CAN);
                    uart_send(YMODEM_CAN);
                    delay_ms(200);
                    udbP("YMODEM FAIL: SOH expected! H0");
                    return false;
                }else{
                    crc_error = false;
                    continue;
                }
            }

            if(received > 1 && received < (2 + 128)){
                data[received - 2] = uart_read();
            }else{
                if(received == 0){
                    soh.block_number = uart_read();
                }else if(received == 1){
                    soh.block_number_bit_reverse = uart_read();

                    if(soh.block_number != (uint8_t)~soh.block_number_bit_reverse || expected_packet_id != soh.block_number){
                        uart_send(YMODEM_CAN);
                        uart_send(YMODEM_CAN);
                        delay_ms(200);
                        udbP("YMODEM FAIL: SOH recv wrong packet! H0");
                        return false;
                    }
                }else if(received == 130){
                    soh.crc16 = (uint16_t)uart_read() << 8; // high byte first
                }else if(received == 131){
                    soh.crc16 |= (uint16_t)uart_read(); // low byte

                    // transfer completed check crc
                    if(crc16_xmodem(data, 128) != soh.crc16){
                        // crc failed retry
                        received = 0;
                        crc_error_count++;
                        crc_error = true;
                        uart_send(YMODEM_NAK);
                        continue;
                    }else{
                        uart_send(YMODEM_ACK);
                        return true;
                    }
                }
            }
            received++;
        }

        if(tp_to_ms(get_now() - start) >= timeout_ms){
            // time out
            uart_send(YMODEM_CAN);
            uart_send(YMODEM_CAN);
            delay_ms(200);
            udbP("YMODEM FAIL: SOH recv Timeout! H0");
            return false;
        }

        if(crc_error_count >= YMODEM_MAX_RETRIES){
            udbP("YMODEM FAIL: CRC16 checks failed! H0");
            uart_send(YMODEM_CAN);
            uart_send(YMODEM_CAN);
            delay_ms(200);
            return false; 
        }
    }
}

bool ymodem_recv_STX(uint64_t timeout_ms, uint8_t* data, uint8_t expected_packet_id){
 time_point start = get_now();
    size_t received = 0;
    int crc_error_count = 0;
    bool crc_error = false;
    ymodem_SOH_STX stx;
    while (true){

        if(uart_available()){
            if(crc_error){
                if(uart_read() != YMODEM_STX){
                    uart_send(YMODEM_CAN);
                    uart_send(YMODEM_CAN);
                    delay_ms(200); 
                    udbP("YMODEM FAIL: STX expected! H0");
                    return false;
                }else{
                    crc_error = false;
                    continue;
                }
            }

            if(received > 1 && received < (2 + 1024)){
                data[received - 2] = uart_read();
            }else{
                if(received == 0){
                    stx.block_number = uart_read();
                }else if(received == 1){
                    stx.block_number_bit_reverse = uart_read();

                    if(stx.block_number != (uint8_t)~stx.block_number_bit_reverse || expected_packet_id != stx.block_number){
                        uart_send(YMODEM_CAN);
                        uart_send(YMODEM_CAN);
                        delay_ms(200);
                        udbP("YMODEM FAIL: STX recv wrong packet! H0");
                        return false;
                    }
                }else if(received == 1026){
                    stx.crc16 = (uint16_t)uart_read() << 8; // high byte first
                }else if(received == 1027){
                    stx.crc16 |= (uint16_t)uart_read(); // low byte

                    // transfer completed check crc
                    if(crc16_xmodem(data, 1024) != stx.crc16){
                        // crc failed retry
                        received = 0;
                        crc_error_count++;
                        crc_error = true;
                        uart_send(YMODEM_NAK);
                        continue;
                    }else{
                        uart_send(YMODEM_ACK);
                        return true;
                    }
                }
            }
            received++;
        }

        if(tp_to_ms(get_now() - start) >= timeout_ms){
            // time out
            uart_send(YMODEM_CAN);
            uart_send(YMODEM_CAN);
            delay_ms(200);
            udbP("YMODEM FAIL: STX recv Timeout! H0");
            return false;
        }

        if(crc_error_count >= YMODEM_MAX_RETRIES){
            uart_send(YMODEM_CAN);
            uart_send(YMODEM_CAN);
            delay_ms(200);
            udbP("YMODEM FAIL: CRC16 checks failed! H0");
            return false; 
        }
    }
}

bool ymodem_recv_data(uint64_t timeout_ms, uint8_t* data, size_t* block_size, bool send_c, uint8_t expected_packet_id){
    char response = 0;
    time_point start = get_now();
    time_point last_c = start;
    bool first = true;
    while (response != YMODEM_SOH && response != YMODEM_STX){ // wait response
        if(send_c && (first || tp_to_ms(get_now() - last_c) >= 1000)){
            uart_send(YMODEM_C);
            last_c = get_now();
            first = false;
        }

        if(uart_available()){
            response = uart_read();
        }

        if(tp_to_ms(get_now() - start) >= timeout_ms){
            // time out
            uart_send(YMODEM_CAN);
            uart_send(YMODEM_CAN);
            delay_ms(200);
            udbP("YMODEM FAIL: SOH/STX recv Timeout! H0");
            return false;
        }
    }

    if(response == YMODEM_SOH){
        // 128 byte
        if(ymodem_recv_SOH(YMODEM_SOH_TIMEOUT, data, expected_packet_id) != true){
            *block_size = 0;
            return false;
        }else{
            *block_size = 128;
            return true;
        }
    }else{
        // 1024 byte
        if(ymodem_recv_STX(YMODEM_STX_TIMEOUT, data, expected_packet_id) != true){
            *block_size = 0;
            return false;
        }else{
            *block_size = 1024;
            return true;
        }
    }

}

bool ymodem_wait_file_name(uint64_t timeout_ms, char* file_name, size_t* file_size){    
    uint8_t received[1024];
    size_t received_size = 0;
    if(ymodem_recv_data(timeout_ms, received, &received_size, true, 0) != true){
        return false;
    }

    // parse it to 3 parts
    size_t offset = 0;

    // name
    strcpy(file_name, (char*)(received + offset));
    offset += strlen(file_name, 256) + 1;

    // size
    *file_size = atoull((char*)(received + offset));
    offset += strlen((char*)(received + offset), 256) + 1;

    // meta data (not needed)

    return true;
}

uint8_t uart_ymodem_recv_file(uint64_t timeout_ms){
    // recv file name & size
    char file_name[256];
    file_name[0] = '\0';
    size_t file_size = 0;
    if(ymodem_wait_file_name(timeout_ms, file_name, &file_size) != true){
        udbP("YMODEM FAIL: Failed to recieve file name! H0");
        return 1;
    }

    // open file at root dir
    
    wide_char_t path[16];
    wstrcpy(path, u"/mounts/uBOOT/");
    wide_char_t wide_file_name[256];
    char_to_utf16_buf(file_name, wide_file_name);
    
    wide_char_t full_file_path[300];
    wide_char_t* strs[2];
    strs[0] = path;
    strs[1] = wide_file_name;
    append_wstrs_ex(full_file_path, strs, 2);

    uint8_t* buf = kmalloc(file_size);

    // recv file
    uart_send(YMODEM_C); // start receiving file data

    size_t bytes_remaining = file_size;
    uint8_t last_packet_number = 0;
    uint8_t received[1024];
    size_t received_size = 0;
    while (bytes_remaining)
    {
        if(ymodem_recv_data(YMODEM_TIMEOUT, received, &received_size, false, last_packet_number + 1) != true){
            kfree(buf);
            udbP("YMODEM FAIL: Transmission failed! H0");
            udbPs();
            udbP_STR("file size: ");
            udbP_DEC(file_size);
            udbPe();

            return 2;
        }else{
            last_packet_number++;
            size_t write_size = received_size;
            if(bytes_remaining < received_size){
                write_size = bytes_remaining;
            }

            memcpy(buf + (file_size - bytes_remaining), received, write_size);

            bytes_remaining -= write_size;
        }
    }

    // wait end of transmission
    char response = 0;
    time_point start = get_now();
    while (response != YMODEM_EOT){ // wait response

        if(uart_available()){
            response = uart_read();
        }

        if(tp_to_ms(get_now() - start) >= YMODEM_TIMEOUT){
            // time out
            uart_send(YMODEM_CAN);
            uart_send(YMODEM_CAN);
            delay_ms(200);
            kfree(buf);
            udbP("YMODEM FAIL: EOT recv Timeout! H0");
            return 3;
        }
    }

    uart_send(YMODEM_ACK);

    // recv last empty block
    if(ymodem_recv_data(YMODEM_TIMEOUT, received, &received_size, true, 0) != true){
        uart_send(YMODEM_CAN);
        uart_send(YMODEM_CAN);
        delay_ms(200);
        kfree(buf);
        udbP("YMODEM FAIL: Transmission failed! H1");
        return 4;
    }

    uart_send(YMODEM_CAN);
    uart_send(YMODEM_CAN);
    delay_ms(200);

    if(create_file(full_file_path) != SUCCESS){
        udbP("YMODEM FAIL: Failed to create file! H0");
        return 5;
    }

    if(write(full_file_path, 0, file_size, buf) != SUCCESS){
        udbP("YMODEM FAIL: Failed to write to the file! H0");
        kfree(buf);
        return 6;
    }

    kfree(buf);

    udbPs();
    udbP_STR("YMODEM DEBUG: File name: \"");
    udbP_STR(file_name);
    udbP_STR("\"");
    udbPe();

    udbPs();
    udbP_STR("YMODEM DEBUG: File size: ");
    udbP_DEC(file_size);
    udbP_STR(" bytes");
    udbPe();

    udbP("YMODEM SUCCESS: Transmission successfuly completed!");
    return 0;
}