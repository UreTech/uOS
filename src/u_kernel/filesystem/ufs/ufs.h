#ifndef UFS_C
#define UFS_C

/*
    üFS2: ÜreTech File System 2
*/

#define UFS2

#include <u_kernel/util/u_ctypes.h>
#include <u_kernel/filesystem/gpt/gpt.h>
#include <u_kernel/objects/uobject.h>

uos_result create_uFS2_partition(wide_char_t* volume_name, partition_info partition, uobject_ref storage_device);
uos_result check_uFS2_partition(partition_info partition, uobject_ref storage_device);
uos_result mount_uFS2_partition(partition_info partition, uobject_ref storage_device);

#endif