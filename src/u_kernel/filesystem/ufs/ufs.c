#include <u_kernel/filesystem/ufs/ufs.h>
#include <u_kernel/memory/u_memory.h>
#include <u_kernel/util/u_cstr_util.h>
#include <u_kernel/util/util.h>

// üFS uBlock Address type
typedef uint64_t uBlockAddr;

typedef uint64_t uFS2_VolumeFlags;
#define uFS2_VFLAG_NAM_BIT ONEBIT(0) // no auto mount
#define uFS2_VFLAG_ROM_BIT ONEBIT(1) // read only mount

#define uFS2_DEFAULT_JOURNAL_SIZE       (128ULL)
#define uFS2_DEFAULT_target_uBlock_size (SIZE_1K * 64) // 64kb target uBlock size

#define uFS2_vmBlock_Signature      "uFS2-uOS\0"
#define uFS2_vmBlock_Signature_size (9ULL)

// üFS volume metadata block (512 byte)
typedef struct
{
    char uFS2_Signature[16]; // should be "uFS2-uOS\0" (9 bytes matter rest is reserved)
    size_t lba_per_uBlock; // lba's per uBlock
    size_t uBlockCount; // count of uBlocks
    uFS2_VolumeFlags volumeFlags;
    uint64_t volume_ownership; // ownership data for determining owner of the volume (can be ignored by the driver DO NOT TRUST)
    wide_char_t volumeName[32]; // last wchar is always \0 (driver overwrites if it is not)

    uBlockAddr rootBlock;

    uBlockAddr journalBlock; // SHOULD BE ALWAYS 0
    size_t journalSize; // count of uBlocks

    uBlockAddr last_known_free_block;

    char padding[512 - 144]; // reserved
}uFS2_vmBLOCK;
_Static_assert(sizeof(uFS2_vmBLOCK) == 512, "uFS2_vmBLOCK must be 512 bytes");

// üBlock
// this meta data is should be at the end of the üBlock
typedef struct{
    uBlockAddr next;
}uFS2_uBlock_foot;
_Static_assert(sizeof(uFS2_uBlock_foot) == 8, "uFS2_uBlock_foot must be 8 bytes");

typedef uint64_t uEntry_flags;
#define uFS2_ENTRY_TYPE_FLAG_MASK            (0xFF)
#define uFS2_ENTRY_TYPE_FLAG_EMPTY           (0x00)
#define uFS2_ENTRY_TYPE_FLAG_FILE            (0x01)
#define uFS2_ENTRY_TYPE_FLAG_DIRECTORY       (0x02)
#define uFS2_ENTRY_TYPE_FLAG_NAME_EXTENSION  (0x03)
#define uFS2_ENTRY_TYPE_FLAG_SYSTEM_CUSTOM   (0x04) // (not implemented) can be added at next uFS2.1

// first 8 bytes of entry
typedef struct
{
    uEntry_flags flags;
}uFS2_uEntry_head;
_Static_assert(sizeof(uFS2_uEntry_head) == 8, "uFS2_uEntry_head must be 8 bytes");

typedef uint64_t uEntry_permission_level; // permission level for who can access this file (smaller is more privileged) (0 is root)


typedef uint64_t uEntry_nEntry_flags; // named entry flags
#define uFS2_ENTRY_nEntry_HEN_FLAG_BIT ONEBIT(0) // entry have a tail of extended name
#define uFS2_ENTRY_nEntry_HID_FLAG_BIT ONEBIT(1) // entry is hidden
#define uFS2_ENTRY_nEntry_NCX_FLAG_BIT ONEBIT(2) // non-root can not access
#define uFS2_ENTRY_nEntry_NRO_FLAG_BIT ONEBIT(3) // non-root read only
#define uFS2_ENTRY_nEntry_NNX_FLAG_BIT ONEBIT(4) // non-root no exec
#define uFS2_ENTRY_nEntry_RNX_FLAG_BIT ONEBIT(5) // root no exec
#define uFS2_ENTRY_nEntry_SYS_FLAG_BIT ONEBIT(6) // system entry (can be useful in kernel for restrictions)
#define uFS2_ENTRY_nEntry_EDT_FLAG_BIT ONEBIT(7) // entry is dirty
#define uFS2_ENTRY_nEntry_FDT_FLAG_BIT ONEBIT(8) // entry folowing data is dirty (file or directory or something else)


// rest is entry it self (total 8 + 120 byte each entry)
typedef struct
{
    uEntry_nEntry_flags flags;
    uEntry_permission_level perm_lvl;
    uBlockAddr data_uBlock_chain_start;
    size_t data_size;
    uint64_t creation_date;
    uint64_t last_update_date;
    wide_char_t name[36];
}uFS2_uEntry_FILE;
_Static_assert(sizeof(uFS2_uEntry_FILE) == 120, "uFS2_uEntry_FILE must be 120 bytes");


typedef struct
{
    uEntry_nEntry_flags flags;
    uEntry_permission_level perm_lvl;
    uBlockAddr directory_table_uBlock_chain_start;
    uint64_t creation_date;
    uint64_t last_update_date;
    wide_char_t name[40];
}uFS2_uEntry_DIRECTORY;
_Static_assert(sizeof(uFS2_uEntry_DIRECTORY) == 120, "uFS2_uEntry_DIRECTORY must be 120 bytes");

typedef struct
{
    uEntry_nEntry_flags flags;
    wide_char_t name[52];
    uint64_t next_long_name_entry; // 0 is end
}uFS2_uEntry_NAME_EXTENSION;
_Static_assert(sizeof(uFS2_uEntry_NAME_EXTENSION) == 120, "uFS2_uEntry_NAME_EXTENSION must be 120 bytes");


// os driver instance handling
typedef struct uFS2_instance
{
    uobject_ref storage_device;
    u_mutex instance_lock;
    partition_info partition;
    uFS2_vmBLOCK vmBlock;
    uint64_t uBlocks_start_lba;
    size_t uBlock_size; // in bytes

    struct uFS2_instance* next;
} uFS2_instance;

uFS2_instance* instances = nullptr;

void uFS2_create_new_instance(uFS2_instance* instance_info){

    if (instances == nullptr) {
        instances = (uFS2_instance*)kmalloc(sizeof(uFS2_instance));
        memcpy(instances, instance_info, sizeof(uFS2_instance));
        instances->next = nullptr;
        return;
    }

    uFS2_instance* current = instances;

    if(current != nullptr){
        // find end of chain
        while(current->next != nullptr){
            current = current->next;
        }

        current->next = (uFS2_instance*)kmalloc(sizeof(uFS2_instance));
        current = current->next;
        memcpy(current, instance_info, sizeof(uFS2_instance));
        current->next = nullptr;
        return;

    }else{
        current = (uFS2_instance*)kmalloc(sizeof(uFS2_instance));
        memcpy(current, instance_info, sizeof(uFS2_instance));
        current->next = nullptr;
        return;
    }
}

// returns nullptr if not found
uFS2_instance* uFS2_find_instance(partition_info partition){
    uFS2_instance* current = instances;
    while(current != nullptr){
        if(!memcmp(&current->partition, &partition, sizeof(partition_info))){
            return current;
        }
        current = current->next;
    }
    return nullptr; // not found
}


// helpers
uos_result write_to_partition(partition_info partition, udevice_storage_function_pointers* stor_device, uint64_t relative_start_lba, size_t lba_count, uint8_t* write_buffer){
    return stor_device->write(partition.start_lba + relative_start_lba, lba_count, write_buffer);
}
uos_result read_from_partition(partition_info partition, udevice_storage_function_pointers* stor_device, uint64_t relative_start_lba, size_t lba_count, uint8_t* read_buffer){
    return stor_device->read(partition.start_lba + relative_start_lba, lba_count, read_buffer);
}
uos_result write_to_uBlock(uFS2_instance* instance, udevice_storage_function_pointers* stor_device, uBlockAddr uBlock_start, size_t uBlock_count, uint8_t* write_buffer){
    if((uBlock_start > instance->vmBlock.uBlockCount) || (uBlock_count > (instance->vmBlock.uBlockCount - uBlock_start))){
        udbP("uFS2 FAIL: requested write uBlock is out side of the volume! H0");
        return FAIL;
    }
    return stor_device->write(instance->partition.start_lba + instance->uBlocks_start_lba + (uBlock_start * instance->vmBlock.lba_per_uBlock), (uBlock_count * instance->vmBlock.lba_per_uBlock), write_buffer);
}
uos_result read_from_uBlock(uFS2_instance* instance, udevice_storage_function_pointers* stor_device, uBlockAddr uBlock_start, size_t uBlock_count, uint8_t* read_buffer){
    if((uBlock_start > instance->vmBlock.uBlockCount) || (uBlock_count > (instance->vmBlock.uBlockCount - uBlock_start))){
        udbP("uFS2 FAIL: requested read uBlock is out side of the volume! H0");
        return FAIL;
    }
    return stor_device->read(instance->partition.start_lba + instance->uBlocks_start_lba + (uBlock_start * instance->vmBlock.lba_per_uBlock), (uBlock_count * instance->vmBlock.lba_per_uBlock), read_buffer);
}


// journaling actions & üFSCode for executing actions

typedef uint16_t uFSAC; // üFS action code
#define uFSAC_NOP (0x00) // do nothing (no args)
#define uFSAC_END (0x01) // end execution (no args)
#define uFSAC_CLB (0x02) // clear uBlocks (no args)
// ...

typedef uint16_t uFSAFlags; // üFS action flags
#define uFSA_IGNORE_FLAG_BIT         ONEBIT(0) // ignores current uFSACode
#define uFSA_JOURNAL_IGNORE_FLAG_BIT ONEBIT(1) // action is meaningless in journal
// ...

typedef uint32_t uFSAAddr; // üFS action memory address

typedef struct{
    uFSAC action;
    uFSAFlags flags;
    uFSAAddr args; // relative address in action memory
    uBlockAddr affected_block_start;
    size_t affected_block_count;
}uFSAction;
_Static_assert(sizeof(uFSAction) == 24, "uFSAction must be 24 bytes");


// üFSCode Buffer
typedef struct
{
    uint8_t* arg_buffer;
    size_t arg_buffer_len;
    size_t arg_buffer_allocated_size;

    uFSAction* actions;
    size_t action_count;
    size_t action_buffer_allocated_count;
}uFSCode_buffer;
_Static_assert(sizeof(uFSCode_buffer) == 48, "uFSCode_buffer must be 48 bytes");

#define uFSCode_action_buffer_expanison_size 64ULL
#define uFSCode_arg_buffer_expanison_size 64ULL

uFSCode_buffer uFS2_uFSC_create_buffer(){
    uFSCode_buffer uBuf;
    uBuf.arg_buffer = kmalloc(uFSCode_arg_buffer_expanison_size);
    uBuf.arg_buffer_len = 0;
    uBuf.arg_buffer_allocated_size = uFSCode_arg_buffer_expanison_size;

    uBuf.actions = kmalloc(sizeof(uFSAction) * uFSCode_action_buffer_expanison_size);
    uBuf.action_count = 0;
    uBuf.action_buffer_allocated_count = uFSCode_action_buffer_expanison_size;

    return uBuf;
}

// WARNING DO NOT FREE THIS BUFFER BECAUSE IT IS GENERATED BY USING INPUT BUFFER!
// FREE THE SOURCE NOT THIS BUFER
uFSCode_buffer uFS2_uFSC_build_journal_buffer(uint8_t* journal_code_buffer, size_t arg_buffer_len, size_t action_count){
    uFSCode_buffer uBuf;
    uBuf.arg_buffer = action_count;
    uBuf.arg_buffer_len = arg_buffer_len;
    uBuf.arg_buffer_allocated_size = arg_buffer_len;

    uBuf.actions = (uFSAction*)(journal_code_buffer + arg_buffer_len);
    uBuf.action_count = action_count;
    uBuf.action_buffer_allocated_count = action_count;

    return uBuf;
}

void uFS2_uFSC_free_buffer(uFSCode_buffer* uBuf){
    kfree(uBuf->actions);
    kfree(uBuf->arg_buffer);
    uBuf->action_count = 0;
    uBuf->action_buffer_allocated_count = 0;
    uBuf->arg_buffer_len = 0;
    uBuf->arg_buffer_allocated_size = 0;
}

void uFS2_uFSC_reset_buffer(uFSCode_buffer* uBuf){
    uFS2_uFSC_free_buffer(uBuf);
    *uBuf = uFS2_uFSC_create_buffer();
}

void uFS2_uFSC_add_action_to_buffer(uFSCode_buffer* uBuf, uFSAction action){
    if(uBuf->action_buffer_allocated_count - uBuf->action_count < 1){
        uBuf->actions = kreloc(uBuf->actions, uBuf->action_buffer_allocated_count * sizeof(uFSAction), (uBuf->action_buffer_allocated_count + uFSCode_action_buffer_expanison_size) * sizeof(uFSAction));
        uBuf->action_buffer_allocated_count += uFSCode_action_buffer_expanison_size;
    }

    memcpy(&(uBuf->actions[uBuf->action_count]), &action, sizeof(uFSAction));
    
    uBuf->action_count++;
}

uFSAAddr uFS2_uFSC_allocate_argument_memory(uFSCode_buffer* uBuf, size_t requested_size){
    if(uBuf->arg_buffer_allocated_size - uBuf->arg_buffer_len < requested_size){
        uBuf->arg_buffer = kreloc(uBuf->arg_buffer, uBuf->arg_buffer_allocated_size, (uBuf->arg_buffer_allocated_size + (uFSCode_arg_buffer_expanison_size + requested_size)));
        uBuf->arg_buffer_allocated_size += (uFSCode_arg_buffer_expanison_size + requested_size);
    }
    
    uBuf->arg_buffer_len += requested_size;
    return uBuf->arg_buffer_len - requested_size;
}

uFSAAddr uFS2_uFSC_allocate_U64(uFSCode_buffer* uBuf){
    return uFS2_uFSC_allocate_argument_memory(uBuf, sizeof(uint64_t));
}
uint64_t* uFS2_uFSC_get_U64(uFSCode_buffer* uBuf, uFSAAddr addr, uint64_t value){ // can return nullptr
    if(addr < uBuf->arg_buffer_len){
        return (uint64_t)(uBuf->arg_buffer + addr);
    }else{
        return nullptr;
    }
}

// clear uBlocks (no args)
void uFS2_uFSC_action_CLB(uFSCode_buffer* uBuf, uBlockAddr clear_start_uBlock, size_t uBlock_count){
    uFSAction action;
    action.action = uFSAC_CLB;
    action.flags = 0;
    action.affected_block_start = clear_start_uBlock;
    action.affected_block_count = uBlock_count;

    uFS2_uFSC_add_action_to_buffer(uBuf, action);
}


// main heart of the uFS2 filesystem
uos_result uFS2_execute_uFSC(uFS2_instance* instance, uFSCode_buffer* uBuf, bool journal_repair_mode){
    udevice_storage_function_pointers* stor_device = _open_storage_device_(instance->storage_device);
    if(stor_device == nullptr) return FAIL;

    uint64_t i = 0;
    bool keep_running = true;
    bool failed = false;
    while(keep_running && i < uBuf->action_count){
        if(uBuf->actions[i].flags & uFSA_IGNORE_FLAG_BIT){
            // ignore
            i++;
            continue;
        }else if(journal_repair_mode && uBuf->actions[i].flags & uFSA_JOURNAL_IGNORE_FLAG_BIT){
            // ignore    
            i++;
            continue;
        }

        switch (uBuf->actions[i].action)
        {
        case uFSAC_NOP:
            // do nothing
            break;

        case uFSAC_END:
            // execution ended eary
            keep_running = false;
            break;

        case uFSAC_CLB:
            // clear uBlocks
            uint8_t* buf = kmalloc(instance->uBlock_size);
            memset(buf, 0x00, instance->uBlock_size);
            for(uint64_t j = 0; j < uBuf->actions[i].affected_block_count; j++){
                if(write_to_uBlock(instance, stor_device, uBuf->actions[i].affected_block_start + j, 1, buf) != SUCCESS){
                    udbP("uFS2 FAIL: Failed to clear uBlocks! H0");
                    failed = true;
                    keep_running = false;
                    kfree(buf);
                    break;
                }
            }
            kfree(buf);
            break;

        default:
            // unknown code
            udbP("uFS2 FAIL: Unknown action! H0");
            
        }

        i++;
    }

    if(uobject_close_object(instance->storage_device) != SUCCESS){
        udbP("uFS2 FAIL: Failed to close storage object! H1");
    }
    
    if(failed){
        return FAIL;
    }

    // execute success
    return SUCCESS;
}

// journaling
typedef uint64_t uFS2_jFLAGS;
#define uFS2_JOURNAL_DIRTY_FLAG               ONEBIT(0) // something done on disk... (check JOURNAL_STATUS for what to do)
#define uFS2_JOURNAL_DIRTY_EDITED_FLAG        ONEBIT(1) // something horribly done on disk... (this flag is only set when driver forced use volume without cleaning journal)
#define uFS2_JOURNAL_CODE_BUFFER_INVALID_FLAG ONEBIT(2) // code buffer is invalid so do not use it
#define uFS2_JOURNAL_VOLUME_MOUNTED_FLAG      ONEBIT(3) // volume is unsafely unmounted if this flag is set
#define uFS2_JOURNAL_STATUS_MASK MASK(0b1111, 4) // what had done (or not done)
#define uFS2_JOURNAL_STATUS_GOOD MASK(0b0000, 4) // status is good
#define uFS2_JOURNAL_STATUS_ACAT MASK(0b0001, 4) // action attempt (this is bad if you see that value while mounting)
#define uFS2_JOURNAL_STATUS_RPAT MASK(0b0010, 4) // repair attempt
#define uFS2_JOURNAL_STATUS_RPDN MASK(0b0011, 4) // repair done
#define uFS2_JOURNAL_STATUS_CDJR MASK(0b0100, 4) // ignore dirty journal and clear journal
// remaining is reserved

typedef struct
{
    uFS2_jFLAGS journal_flags;

    size_t code_buffer_size; // total of arg + action buffers
    size_t arg_buffer_len;
    size_t action_count;
    uint32_t journal_code_buffer_crc; // calculated using code buffer
    
    uint32_t journal_header_crc; // calculated using the things above

    char padding[512 - 40]; // reserved
}uFS2_journal_header;
_Static_assert(sizeof(uFS2_journal_header) == 512, "uFSCode_buffer must be 512 bytes");

uos_result uFS2_read_journal_header(uFS2_instance* instance, udevice_storage_function_pointers* stor_device, uFS2_journal_header* header){
    if(stor_device->get_lba_size() == sizeof(uFS2_journal_header)){
        if(read_from_partition(instance->partition, stor_device, 1, 1, header) != SUCCESS){
            udbP("uFS2 FAIL: Failed to read journal! H0");
            return FAIL;
        }
    }else{
        uint8_t* buf = kmalloc(stor_device->get_lba_size());
        if(read_from_partition(instance->partition, stor_device, 1, 1, buf) != SUCCESS){
            udbP("uFS2 FAIL: Failed to read journal! H1");
            kfree(buf);
            return FAIL;
        }
        memcpy(header, buf, sizeof(uFS2_journal_header));
        kfree(buf);
    }

    return SUCCESS;
}
uos_result uFS2_read_journal_code_buffer(uFS2_instance* instance, udevice_storage_function_pointers* stor_device, size_t size, uint8_t* read_buffer){
    if(size % stor_device->get_lba_size() == 0){
        if(read_from_partition(instance->partition, stor_device, 2, size / stor_device->get_lba_size(), read_buffer) != SUCCESS){
            udbP("uFS2 FAIL: Failed to read journal! H0");
            return FAIL;
        }
    }else{
        size_t total_lba_count = (size + stor_device->get_lba_size() - 1) / stor_device->get_lba_size();
        uint8_t* buf = kmalloc(total_lba_count * stor_device->get_lba_size());
        if(read_from_partition(instance->partition, stor_device, 2, total_lba_count, buf) != SUCCESS){
            udbP("uFS2 FAIL: Failed to read journal! H1");
            kfree(buf);
            return FAIL;
        }
        memcpy(read_buffer, buf, size);
        kfree(buf);
    }

    return SUCCESS;
}
uos_result uFS2_write_journal_header(uFS2_instance* instance, udevice_storage_function_pointers* stor_device, uFS2_journal_header* header){
    if(stor_device->get_lba_size() == sizeof(uFS2_journal_header)){
        if(write_to_partition(instance->partition, stor_device, 1, 1, header) != SUCCESS){
            udbP("uFS2 FAIL: Failed to write journal! H0");
            return FAIL;
        }
    }else{
        uint8_t* buf = kmalloc(stor_device->get_lba_size());

        // read and then merge and write back
        if(read_from_partition(instance->partition, stor_device, 1, 1, buf) != SUCCESS){
            udbP("uFS2 FAIL: Failed to read journal! H2");
            kfree(buf);
            return FAIL;
        }
        memcpy(buf, header, sizeof(uFS2_journal_header));

        if(write_to_partition(instance->partition, stor_device, 1, 1, buf) != SUCCESS){
            udbP("uFS2 FAIL: Failed to write to journal! H1");
            kfree(buf);
            return FAIL;
        }
        
        kfree(buf);
    }

    return SUCCESS;
}
uos_result uFS2_write_journal_code_buffer(uFS2_instance* instance, udevice_storage_function_pointers* stor_device, size_t size, uint8_t* write_buffer){
    if(size % stor_device->get_lba_size() == 0){
        if(write_to_partition(instance->partition, stor_device, 2, size / stor_device->get_lba_size(), write_buffer) != SUCCESS){
            udbP("uFS2 FAIL: Failed to write journal! H0");
            return FAIL;
        }
    }else{
        size_t total_lba_count = (size + stor_device->get_lba_size() - 1) / stor_device->get_lba_size();
        uint8_t* buf = kmalloc(total_lba_count * stor_device->get_lba_size());
        memcpy(buf, write_buffer, total_lba_count * stor_device->get_lba_size());

        if(write_to_partition(instance->partition, stor_device, 2, total_lba_count, buf) != SUCCESS){
            udbP("uFS2 FAIL: Failed to write to journal! H1");
            kfree(buf);
            return FAIL;
        }
        
        kfree(buf);
    }

    return SUCCESS;
}

uos_result uFS2_repair_volume_using_journal(uFS2_instance* instance, uFS2_journal_header journal){
    // check code buffer invalid flag
    if(journal.journal_flags & uFS2_JOURNAL_CODE_BUFFER_INVALID_FLAG){
        udbP("uFS2 FAIL: Journal code buffer is flagged as invalid! Can not repair the volume via journal code!");
        return FAIL;
    }

    // check crc32 of the code buffer
    udevice_storage_function_pointers* stor_device = _open_storage_device_(instance->storage_device);
    if(stor_device == nullptr) return FAIL;

    uint8_t* code_buffer = kmalloc(journal.code_buffer_size);
    if(uFS2_read_journal_code_buffer(instance, stor_device, journal.code_buffer_size, code_buffer) != SUCCESS){
        if(uobject_close_object(instance->storage_device) != SUCCESS){
            udbP("uFS2 FAIL: Failed to close storage object! H1");
        }
        kfree(code_buffer);
        return FAIL;
    }

    if(journal.journal_code_buffer_crc != crc32_aarch64(code_buffer, journal.code_buffer_size)){
        udbP("uFS2 FAIL: Journal code crc32 is not matching! Can not repair any further.");
        if(uobject_close_object(instance->storage_device) != SUCCESS){
            udbP("uFS2 FAIL: Failed to close storage object! H1");
        }
        kfree(code_buffer);
        return FAIL;
    }

    if(uobject_close_object(instance->storage_device) != SUCCESS){
        udbP("uFS2 FAIL: Failed to close storage object! H1");
        kfree(code_buffer);
        return FAIL;
    }

    // build code buffer and execute it as journal mode
    uFSCode_buffer uBuf = uFS2_uFSC_build_journal_buffer(code_buffer, journal.arg_buffer_len, journal.action_count);
    
    if(uFS2_execute_uFSC(instance, &uBuf, true) != SUCCESS){
        udbP("uFS2 FAIL: Failed to execute code buffer in journal mode!");
        kfree(code_buffer);
        return FAIL;
    }

    kfree(code_buffer);
    return SUCCESS;
}

uos_result uFS2_check_journal(uFS2_instance* instance){
    udevice_storage_function_pointers* stor_device = _open_storage_device_(instance->storage_device);
    if(stor_device == nullptr) return FAIL;

    // read journal header
    uFS2_journal_header journal;
    if(uFS2_read_journal_header(instance, stor_device, &journal) != SUCCESS){
        udbP("uFS2 FAIL: Failed to read journal header!");
        if(uobject_close_object(instance->storage_device) != SUCCESS){
            udbP("uFS2 FAIL: Failed to close storage object! H1");
        }
        return FAIL;
    }

    // check crc32
    if(journal.journal_header_crc != crc32_aarch64(&journal, 60)){
        // crc32 mismatch
        udbP("uFS2 WARNING: Journal header crc32 mismatch! Clearing journal...");

        memset(&journal, 0x0, sizeof(uFS2_journal_header));
        journal.journal_code_buffer_crc = crc32_aarch64(nullptr, 0);
        journal.journal_header_crc = crc32_aarch64(&journal, 60); // first 60 bytes used in header crc32

        if(uFS2_write_journal_header(instance, stor_device, &journal) != SUCCESS){
            udbP("uFS2 FAIL: Failed to write journal header!");
            if(uobject_close_object(instance->storage_device) != SUCCESS){
                udbP("uFS2 FAIL: Failed to close storage object! H1");
            }
            return FAIL;
        }
        udbP("uFS2 INFO: Journal is cleared! Keep an eye on the health of the volume.");
        return SUCCESS;
    }else{
        // crc32 pass
        // check flags etc.
        if(journal.journal_flags & uFS2_JOURNAL_DIRTY_EDITED_FLAG){
            udbP("uFS2 FAIL: Journal is dirty and edited! Use an advaced repair tool for this volume!");
            if(uobject_close_object(instance->storage_device) != SUCCESS){
                udbP("uFS2 FAIL: Failed to close storage object! H1");
            }
            return FAIL;
        }else if(journal.journal_flags & uFS2_JOURNAL_DIRTY_FLAG){
            udbP("uFS2 WARNING: Journal is dirty! repairing...");

            if((journal.journal_flags & uFS2_JOURNAL_STATUS_MASK) == uFS2_JOURNAL_STATUS_GOOD){
                udbP("uFS2 INFO: Journal status is GOOD, no repair required.");
                if(uobject_close_object(instance->storage_device) != SUCCESS){
                    udbP("uFS2 FAIL: Failed to close storage object! H1");
                }
                return SUCCESS;
            }else if((journal.journal_flags & uFS2_JOURNAL_STATUS_MASK) == uFS2_JOURNAL_STATUS_ACAT){
                udbP("uFS2 WARNING: An action is not done, reparing filesystem via journal...");
                if(uobject_close_object(instance->storage_device) != SUCCESS){
                    udbP("uFS2 FAIL: Failed to close storage object! H1");
                }
                if(uFS2_repair_volume_using_journal(instance, journal) != SUCCESS){
                    return FAIL;
                }else{
                    return SUCCESS;
                }
            }else if((journal.journal_flags & uFS2_JOURNAL_STATUS_MASK) == uFS2_JOURNAL_STATUS_RPAT){
                udbP("uFS2 WARNING: An repair attemp is not done, reparing filesystem via journal...");
                if(uobject_close_object(instance->storage_device) != SUCCESS){
                    udbP("uFS2 FAIL: Failed to close storage object! H1");
                }
                if(uFS2_repair_volume_using_journal(instance, journal) != SUCCESS){
                    return FAIL;
                }else{
                    return SUCCESS;
                }
            }else if((journal.journal_flags & uFS2_JOURNAL_STATUS_MASK) == uFS2_JOURNAL_STATUS_RPDN){
                udbP("uFS2 INFO: An repair attemp is done on the volume, no repair needed.");
                if(uobject_close_object(instance->storage_device) != SUCCESS){
                    udbP("uFS2 FAIL: Failed to close storage object! H1");
                }
                return SUCCESS;
            }else if((journal.journal_flags & uFS2_JOURNAL_STATUS_MASK) == uFS2_JOURNAL_STATUS_CDJR){
                udbP("uFS2 WARNING: Ignore journal dirty is set! Use an advaced repair tool for this volume!");
                if(uobject_close_object(instance->storage_device) != SUCCESS){
                    udbP("uFS2 FAIL: Failed to close storage object! H1");
                }
                return FAIL;
            }

        }else if(journal.journal_flags & uFS2_JOURNAL_VOLUME_MOUNTED_FLAG){
            udbP("uFS2 INFO: Volume is just unmounted unsafely, no repair required.");
            if(uobject_close_object(instance->storage_device) != SUCCESS){
                udbP("uFS2 FAIL: Failed to close storage object! H1");
            }
            return SUCCESS;
        }
    }
}


uos_result create_uFS2_partition(wide_char_t* volume_name, partition_info partition, uobject_ref storage_device){

    udevice_storage_function_pointers* stor_device = _open_storage_device_(storage_device);
    if(stor_device == nullptr) return FAIL;

    size_t vol_name_len = wstrlen(volume_name, 40);
    if(vol_name_len > 31 || vol_name_len == 0){
        udbP("uFS2 FAIL: Volume is can not be empty or longer than 31 characters! H0");
    }

    size_t device_lba_size = stor_device->get_lba_size();

    if(device_lba_size < 512 || device_lba_size > uFS2_DEFAULT_target_uBlock_size){
        udbP("uFS2 FAIL: Device lba size is less than 512 or more than 64kb! H0");
        if(uobject_close_object(storage_device) != SUCCESS){
            udbP("uFS2 FAIL: Failed to close storage object! H1");
        }
        return FAIL;
    }

    uFS2_vmBLOCK vmBlock;
    strcpy(vmBlock.uFS2_Signature, "uFS2-uOS\0");
    vmBlock.volumeFlags = 0;
    vmBlock.volume_ownership = 0;
    wstrcpy(vmBlock.volumeName, volume_name);
    vmBlock.journalBlock = 0; // first uBlock
    vmBlock.journalSize = uFS2_DEFAULT_JOURNAL_SIZE;
    vmBlock.rootBlock = vmBlock.journalBlock + vmBlock.journalSize; // first üBlock after journal

    vmBlock.lba_per_uBlock = uFS2_DEFAULT_target_uBlock_size / device_lba_size;
    vmBlock.uBlockCount = (partition.lba_count - (1 + (vmBlock.journalSize * vmBlock.lba_per_uBlock))) / vmBlock.lba_per_uBlock;

    if(((vmBlock.uBlockCount + vmBlock.journalSize) * vmBlock.lba_per_uBlock) + 1 > partition.lba_count){
        udbP("uFS2 FAIL: Partition size is not enough! H0");
        if(uobject_close_object(storage_device) != SUCCESS){
            udbP("uFS2 FAIL: Failed to close storage object! H1");
        }
        return FAIL;
    }

    // write vmBlock to volume
    uint8_t* vmBlock_buf = kmalloc(device_lba_size);
    memcpy(vmBlock_buf, &vmBlock, sizeof(uFS2_vmBLOCK));
    if(write_to_partition(partition, stor_device, 0, 1, vmBlock_buf) != SUCCESS){
        udbP("uFS2 FAIL: Failed to write vmBlock! H0");
        kfree(vmBlock_buf);
        if(uobject_close_object(storage_device) != SUCCESS){
            udbP("uFS2 FAIL: Failed to close storage object! H1");
        }
        return FAIL;
    }
    kfree(vmBlock_buf);

    if(uobject_close_object(storage_device) != SUCCESS){
        udbP("uFS2 FAIL: Failed to close storage object! H1");
        return FAIL;
    }
    stor_device = nullptr;

    // create a temporal instance for further operations
    uFS2_instance tmp_inst;
    u_mutex_init(&(tmp_inst.instance_lock));
    tmp_inst.next = nullptr;
    memcpy(&tmp_inst.partition, &partition, sizeof(partition_info));
    tmp_inst.storage_device = storage_device;
    tmp_inst.uBlock_size = device_lba_size * vmBlock.lba_per_uBlock;
    tmp_inst.uBlocks_start_lba = 1; // lba0 is vmBlock
    memcpy(&tmp_inst.vmBlock, &vmBlock, sizeof(uFS2_vmBLOCK));

    // create code buffer
    uFSCode_buffer uBuf = uFS2_uFSC_create_buffer();

    uFS2_uFSC_action_CLB(&uBuf, vmBlock.journalBlock, vmBlock.journalSize); // clear journal
    uFS2_uFSC_action_CLB(&uBuf, vmBlock.rootBlock, 1); // clear root dir

    // execute buffer
    if(uFS2_execute_uFSC(&tmp_inst, &uBuf, false) != SUCCESS){
        udbP("uFS2 FAIL: Failed to execute an action buffer! H0");
        return FAIL;
    }

    // free buffer
    uFS2_uFSC_free_buffer(&uBuf);

    // then calculate right crc32 for journal for not exploding while mounting
    uFS2_journal_header journal;
    memset(&journal, 0x0, sizeof(uFS2_journal_header));
    journal.journal_code_buffer_crc = crc32_aarch64(nullptr, 0);
    journal.journal_header_crc = crc32_aarch64(&journal, 60); // first 60 bytes used in header crc32

    stor_device = _open_storage_device_(storage_device);
    if(stor_device == nullptr) return FAIL;

    if(uFS2_write_journal_header(&tmp_inst, stor_device, &journal) != SUCCESS){
        udbP("uFS2 FAIL: Failed to write journal header! H0");
        if(uobject_close_object(storage_device) != SUCCESS){
            udbP("uFS2 FAIL: Failed to close storage object! H1");
        }
        return FAIL;
    }
    
    if(uobject_close_object(storage_device) != SUCCESS){
        udbP("uFS2 FAIL: Failed to close storage object! H1");
        return FAIL;
    }

    // prepare root directory
    // nothing need to be done

    return SUCCESS;
}

uos_result check_uFS2_partition(partition_info partition, uobject_ref storage_device){
    udevice_storage_function_pointers* stor_device = _open_storage_device_(storage_device);
    if(stor_device == nullptr) return FAIL;

    uos_result result = FAIL;

    if(stor_device->get_lba_size() < 512 || stor_device->get_lba_size() > uFS2_DEFAULT_target_uBlock_size){
        udbP("uFS2 FAIL: Device lba size is less than 512 or more than 64kb! H0");
        return FAIL;
    }else{
        // read vmBlock
        uint8_t* vmBlock_buf = kmalloc(stor_device->get_lba_size());
        if(read_from_partition(partition, stor_device, 0, 1, vmBlock_buf) != SUCCESS){
            udbP("uFS2 FAIL: Failed to read vmBlock! H0");
            kfree(vmBlock_buf);
            result = FAIL;
        }else{
            uFS2_vmBLOCK* vmBlock = (uFS2_vmBLOCK* )vmBlock_buf;
            if(memcmp(vmBlock->uFS2_Signature, uFS2_vmBlock_Signature, uFS2_vmBlock_Signature_size)){
                // signature is not matching
                kfree(vmBlock_buf);
                result = FAIL;
            }else if(vmBlock->journalBlock != 0){
                // journal block must be 0 ALL TIMES
                result = FAIL;
            }else if(!((vmBlock->uBlockCount * vmBlock->lba_per_uBlock) + 1 <= (partition.lba_count))){
                // unreasonable uBlock count
                kfree(vmBlock_buf);
                result = FAIL;
            }else if((vmBlock->journalBlock < vmBlock->rootBlock) && ((vmBlock->journalBlock + vmBlock->journalSize) > vmBlock->rootBlock)){
                // journal conflicts with root
                kfree(vmBlock_buf);
                result = FAIL;
            }else{
                // basic partition check success
                kfree(vmBlock_buf);
                result = SUCCESS;
            }
        }
    }

    if(uobject_close_object(storage_device) != SUCCESS){
        udbP("uFS2 FAIL: Failed to close storage object! H1");
    }

    return result;
}

uos_result mount_uFS2_partition(partition_info partition, uobject_ref storage_device){
    if(check_uFS2_partition(partition, storage_device) != SUCCESS){
        udbP("uFS2 FAIL: Failed to verify vmBlock! H0");
        return FAIL;
    }

    udevice_storage_function_pointers* stor_device = _open_storage_device_(storage_device);
    if(stor_device == nullptr) return FAIL;

    size_t device_lba_size = stor_device->get_lba_size();

    // read vmBlock
    uint8_t* vmBlock_buf = kmalloc(device_lba_size);
    if(read_from_partition(partition, stor_device, 0, 1, vmBlock_buf) != SUCCESS){
        udbP("uFS2 FAIL: Failed to read vmBlock! H0");
        kfree(vmBlock_buf);
        if(uobject_close_object(storage_device) != SUCCESS){
            udbP("uFS2 FAIL: Failed to close storage object! H1");
        }
        return FAIL;
    }
    uFS2_vmBLOCK* vmBlock = (uFS2_vmBLOCK* )vmBlock_buf;

    // create a instance prototype for now
    uFS2_instance inst;
    u_mutex_init(&(inst.instance_lock));
    inst.next = nullptr;
    memcpy(&inst.partition, &partition, sizeof(partition_info));
    inst.storage_device = storage_device;
    inst.uBlock_size = device_lba_size * vmBlock->lba_per_uBlock;
    inst.uBlocks_start_lba = 1; // lba0 is vmBlock
    memcpy(&inst.vmBlock, vmBlock, sizeof(uFS2_vmBLOCK));

    if(uobject_close_object(storage_device) != SUCCESS){
        udbP("uFS2 FAIL: Failed to close storage object! H1");
        return FAIL;
    }

    // check journal and repair it if needed
    if(uFS2_check_journal(&inst) != SUCCESS){
        udbP("uFS2 FAIL: Failed to check or/and repair journal! H0");
        return FAIL;
    }

}
