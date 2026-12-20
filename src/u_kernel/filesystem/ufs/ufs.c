#include <u_kernel/filesystem/ufs/ufs.h>
#include <u_kernel/memory/u_memory.h>
#include <u_kernel/util/u_cstr_util.h>

// üFS uBlock Address type
typedef uint64_t uBlockAddr;

typedef uint64_t uFS2_VolumeFlags;
#define uFS2_VFLAG_NAM_BIT ONEBIT(0) // no auto mount
#define uFS2_VFLAG_ROM_BIT ONEBIT(1) // read only mount

#define uFS2_DEFAULT_JOURNAL_SIZE       (128ULL)
#define uFS2_DEFAULT_target_uBlock_size (SIZE_1K * 64) // 64kb target uBlock size

// üFS volume metadata block (512 byte)
typedef struct
{
    char uFS2_Signature[16]; // should be "uFS2-uOS\0" (9 bytes matter rest is reserved)
    size_t lba_per_uBlock; // lba's per uBlock
    size_t uBlockCount; // count of uBlocks
    uFS2_VolumeFlags volumeFlags;
    uint64_t volume_ownership; // ownership data for determining owner of the volume (can be ignored by the driver DO NOT TRUST)
    wide_char_t volumeName[32];

    uBlockAddr rootBlock;

    uBlockAddr journalBlock;
    size_t journalSize; // count of uBlocks

    char padding[512 - 136]; // reserved
}uFS2_vmBLOCK;
_Static_assert(sizeof(uFS2_vmBLOCK) == 512, "uFS2_vmBLOCK must be 512 bytes");

// üBlock
// this meta data is should be at the end of the üBlock
typedef struct{
    uBlockAddr next;
}uFS2_uBlock_foot;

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

typedef uint64_t uEntry_permission_level; // permission level for who can access this file (smaller is more privileged) (0 is root)

typedef uint64_t uEntry_FILE_flags;
#define uFS2_ENTRY_FILE_HEN_FLAG_BIT ONEBIT(0) // file have a tail of extended name
#define uFS2_ENTRY_FILE_HID_FLAG_BIT ONEBIT(1) // file is hidden
#define uFS2_ENTRY_FILE_NCX_FLAG_BIT ONEBIT(2) // non-root can not access
#define uFS2_ENTRY_FILE_NRO_FLAG_BIT ONEBIT(3) // non-root read only
#define uFS2_ENTRY_FILE_NNX_FLAG_BIT ONEBIT(4) // non-root no exec
#define uFS2_ENTRY_FILE_RNX_FLAG_BIT ONEBIT(5) // root no exec
#define uFS2_ENTRY_FILE_SYS_FLAG_BIT ONEBIT(6) // system file (can be useful in kernel for restrictions)

// rest is entry it self (total 16 + 112 byte each entry)
typedef struct
{
    uEntry_FILE_flags flags;
    uEntry_permission_level perm_lvl;
}uFS2_uEntry_FILE;


// helpers
uos_result write_to_partition(partition_info partition, udevice_storage_function_pointers* stor_device, uint64_t relative_start_lba, size_t lba_count, uint8_t* write_buffer){
    return stor_device->write(partition.start_lba + relative_start_lba, lba_count, write_buffer);
}
uos_result read_from_partition(partition_info partition, udevice_storage_function_pointers* stor_device, uint64_t relative_start_lba, size_t lba_count, uint8_t* read_buffer){
    return stor_device->read(partition.start_lba + relative_start_lba, lba_count, read_buffer);
}

uos_result create_uFS2_partition(wide_char_t* volume_name, partition_info partition, uobject_ref storage_device){

    udevice_storage_function_pointers* stor_device = _open_storage_device_(storage_device);
    if(stor_device == nullptr) return FAIL;

    if(stor_device->get_lba_size() < 512 || stor_device->get_lba_size() > uFS2_DEFAULT_target_uBlock_size){
        udbP("uFS2 FAIL: Device lba size is less than 512 or more than 64kb! H0");
    }

    uFS2_vmBLOCK vmBlock;
    strcpy(vmBlock.uFS2_Signature, "uFS2-uOS\0");
    vmBlock.volumeFlags = 0;
    vmBlock.volume_ownership = 0;
    wstrcpy(vmBlock.volumeName, volume_name);
    vmBlock.journalBlock = 0; // first uBlock
    vmBlock.journalSize = uFS2_DEFAULT_JOURNAL_SIZE;
    vmBlock.rootBlock = vmBlock.journalBlock + vmBlock.journalSize; // first üBlock after journal

    vmBlock.lba_per_uBlock = uFS2_DEFAULT_target_uBlock_size / stor_device->get_lba_size();
    vmBlock.uBlockCount = (partition.lba_count - (1 + (vmBlock.journalSize * vmBlock.lba_per_uBlock))) / vmBlock.lba_per_uBlock;

    if(((vmBlock.uBlockCount + vmBlock.journalSize) * vmBlock.lba_per_uBlock) + 1 > partition.lba_count){
        udbP("uFS2 FAIL: Partition size is not enough! H0");
        return FAIL;
    }

    // write vmBlock to volume
    uint8_t* vmBlock_buf = kmalloc(stor_device->get_lba_size());
    memcpy(vmBlock_buf, &vmBlock, sizeof(uFS2_vmBLOCK));
    if(write_to_partition(partition, stor_device, 0, 1, vmBlock_buf) != SUCCESS){
        udbP("uFS2 FAIL: Failed to write vmBlock! H0");
        kfree(vmBlock_buf);
        return FAIL;
    }
    kfree(vmBlock_buf);

    // prepare root directory


}