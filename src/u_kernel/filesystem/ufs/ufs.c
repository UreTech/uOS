#include <u_kernel/filesystem/ufs/ufs.h>
#include <u_kernel/memory/u_memory.h>
#include <u_kernel/util/u_cstr_util.h>

// üFS uBlock Address type
typedef uint64_t uBlockAddr;

typedef uint64_t uFS2_VolumeFlags;
#define uFS2_VFLAG_NAM ONEBIT(0) // no auto mount
#define uFS2_VFLAG_ROM ONEBIT(1) // read only mount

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


uos_result create_uFS2_partition(wide_char_t* volume_name, partition_info partition, uobject_ref storage_device){

    udevice_storage_function_pointers* stor_device = _open_storage_device_(storage_device);
    if(stor_device == nullptr) return FAIL;

    uFS2_vmBLOCK vmBlock;
    strcpy(vmBlock.uFS2_Signature, "uFS2-uOS\0");
    vmBlock.lba_per_uBlock = stor_device->get_lba_size();
    vmBlock.uBlockCount = 0;
    vmBlock.volumeFlags = 0;
    vmBlock.volume_ownership = 0;
    wstrcpy(vmBlock.volumeName, volume_name);
    vmBlock.journalBlock = 0; // first uBlock
    vmBlock.journalSize = uFS2_DEFAULT_JOURNAL_SIZE;
    vmBlock.rootBlock = vmBlock.journalBlock + vmBlock.journalSize; // first uBlock after journal

}