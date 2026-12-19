/*
uOS Kernel Version: U26Q3-AArch64-Urik4
*/

#include <uConfig.h>

#include <u_kernel/drivers/gpio/u_gpio.h> // basic gpio
#include <u_kernel/drivers/uart/u_uart.h>

// #include "u_display.h" // basic display
#include <u_kernel/util/random/u_rand.h>   // hardware & seed random

#include <u_kernel/memory/u_memory.h>

#include <u_kernel/framework/SupervisorRequestHandler/u_SuperRH.h>

#include <u_kernel/drivers/emmc/u_emmc.h>

#include <u_kernel/filesystem/vfs/vfs.h>
#include <u_kernel/filesystem/gpt/gpt.h>
#include <u_kernel/filesystem/fat/fat.h>

#include <u_kernel/util/u_cstr_util.h>

#include <u_kernel/arch/arm/u_arm.h>

#include <u_kernel/framework/threading/u_thread.h>

#include <u_kernel/memory/u_mmu.h>

#include <u_kernel/uFX/u_uFX.h>

#include <u_kernel/util/ymodem/ymodem.h>

u64 elapsedMS;
time_point start, end;
size_t freeBytes;

void t1()
{
	uart_print("T1 Joined!\n");
	while (1)
	{
		delay_ms(1002);
		uart_print("Im 1.002s!\n");
	}
}

void t2()
{
	uart_print("T2 Joined!\n");
	while (1)
	{
		delay_ms(1001);
		uart_print("Im 1.001s!\n");
	}
}

#ifdef CONFIG_UBOOT_PI4

void UBOOT_Term_lis(const char* dir_path){
	_vfs_debug_list_under_dir_(dir_path);
}

void UBOOT_Term_lisp(const wide_char_t* dir_path){
	wide_char_t** names = nullptr;
	size_t name_count = 0;
	if(get_dir_childs(dir_path, &names, &name_count) != SUCCESS){
		uart_print("lisp: failed to list \"");
		uart_print_w(dir_path);
		uart_print("\"\n");
	}else{
		uart_print("\"");
		uart_print_w(dir_path);
		uart_print("\" :");
		for(size_t i = 0; i < name_count; i++){
			if(names[i] != nullptr){
				uart_print("\n\"");
				uart_print_w(names[i]);
				uart_print("\"");
			}
		}
	}

	if(names != nullptr){
		for(size_t i = 0; i < name_count; i++){
			if(names[i] != nullptr){
				kfree(names[i]);
			}
		}
		kfree(names);
	}
}

void UBOOT_Term_mov(const wide_char_t* src, const wide_char_t* dst){
	if(move(src, dst) != SUCCESS){
		uart_print("mov: failed to move \"");
		uart_print_w(src);
		uart_print("\" to \"");
		uart_print_w(dst);
		uart_print("\"\n");
	}else{
		uart_print("\"");
		uart_print_w(src);
		uart_print("\" moved to \"");
		uart_print_w(dst);
		uart_print("\"\n");
	}
}

void UBOOT_Term_cpy(const wide_char_t* src, const wide_char_t* dst){
	if(copy(src, dst) != SUCCESS){
		uart_print("mov: failed to copy \"");
		uart_print_w(src);
		uart_print("\" to \"");
		uart_print_w(dst);
		uart_print("\"\n");
	}else{
		uart_print("\"");
		uart_print_w(src);
		uart_print("\" copied to \"");
		uart_print_w(dst);
		uart_print("\"\n");
	}
}

void UBOOT_Term_del(const wide_char_t* file_path){
	if(delete(file_path) != SUCCESS){
		uart_print("del: failed to delete \"");
		uart_print_w(file_path);
		uart_print("\"\n");
	}else{
		uart_print("\"");
		uart_print_w(file_path);
		uart_print("\" deleted\n");
	}
}

void UBOOT_Term_mdr(const wide_char_t* dir_path){
	if(create_directory(dir_path) != SUCCESS){
		uart_print("mdr: failed to create directory \"");
		uart_print_w(dir_path);
		uart_print("\"\n");
	}else{
		uart_print("\"");
		uart_print_w(dir_path);
		uart_print("\" directory created\n");
	}
}

void UBOOT_MAIN(bool fastboot){
	// try to find a bootable üOS or wait in UBOOT terminal

	bool terminal_mode = false;

	char terinp[300];
	if(!fastboot){
		for(int i = 0; i < 10; i++){
			uart_print("press \"u\" for UBOOT Terminal...\n");
			if (uart_available())
			{
				uart_input(terinp, 300);
				if(!strcmp(terinp, "u")){
					uart_print("UBOOT Terminal selected!\n");
					terminal_mode = true;
					break;
				}
			}
			delay_ms(1000);
		}
	}

	if(terminal_mode){
		while (true)
		{
			if (uart_available()){
				uart_input(terinp, 300);

				size_t arg_count = parse_read_count(terinp, ' ');

				char arg0[255];
				char arg1[255];
				char arg2[255];

				parse_read(arg0, terinp, ' ', 0);
				if(arg_count > 1){
					parse_read(arg1, terinp, ' ', 1);
				}
				if(arg_count > 2){
					parse_read(arg2, terinp, ' ', 2);
				}

				if(!strcmp(arg0, "ymodem")){
					if(arg_count != 1){
						uart_print("ymodem, does not take a argument!\n");
						continue;
					}
					uart_print("ymodem waiting, please start transfer!\n");
					uint8_t res  = uart_ymodem_recv_file(600000);
					if(res != 0){
						uart_print("fart fart fart at ");
						uart_print_dec(res);
						uart_print("\n");
					}
				}else if(!strcmp(arg0, "retry")){
					if(arg_count != 1){
						uart_print("retry, does not take a argument!\n");
						continue;
					}
					uart_print("retrying to boot...\n");
					UBOOT_MAIN(true);
				}else if(!strcmp(arg0, "lis")){
					if(arg_count != 2){
						uart_print("lis, takes one argument!\n");
					}else{
						UBOOT_Term_lis(arg1);
					}
				}else if(!strcmp(arg0, "lisp")){
					if(arg_count != 2){
						uart_print("lisp, takes one argument!\n");
					}else{
						wide_char_t dir_path[256];
						char_to_utf16_buf(arg1, dir_path);
						UBOOT_Term_lisp(dir_path);
					}
				}else if(!strcmp(arg0, "mov")){
					if(arg_count != 3){
						uart_print("mov, takes two arguments!\n");
					}else{
						wide_char_t src_path[256];
						char_to_utf16_buf(arg1, src_path);
						wide_char_t dst_path[256];
						char_to_utf16_buf(arg2, dst_path);
						UBOOT_Term_mov(src_path, dst_path);
					}
				}else if(!strcmp(arg0, "cpy")){
					if(arg_count != 3){
						uart_print("cpy, takes two arguments!\n");
					}else{
						wide_char_t src_path[256];
						char_to_utf16_buf(arg1, src_path);
						wide_char_t dst_path[256];
						char_to_utf16_buf(arg2, dst_path);
						UBOOT_Term_cpy(src_path, dst_path);
					}
				}else if(!strcmp(arg0, "del")){
					if(arg_count != 2){
						uart_print("del, takes one argument!\n");
					}else{
						wide_char_t file_path[256];
						char_to_utf16_buf(arg1, file_path);
						UBOOT_Term_del(file_path);
					}
				}else if(!strcmp(arg0, "mdr")){
					if(arg_count != 2){
						uart_print("mdr, takes one argument!\n");
					}else{
						wide_char_t file_path[256];
						char_to_utf16_buf(arg1, file_path);
						UBOOT_Term_mdr(file_path);
					}
				}
			}
		}
		
	}else{
		uart_print("no boot available\n");
	}

}
#endif

void main()
{
	uart_init(UA_B3000K);
	led_init();
	srand(0x330633);
	init_hardware_rng();

	vbar_set(_el1_vectors_);

	udbP("kernel wake up!");

	// some systems use this variable so pre assigning prevents too many bugs
	current_thread = UOS_KERNEL_THREAD_ID;

	// init page allocator
	udbP("Starting UMP system...");
	ump_allocator_init_mem();
	ump_allocator_init_vmem();
	udbP("UMP system started!");

	// init heap allocator
	udbP("Starting UHP system...");
	init_kernel_base_heaps();
	udbP("UHP system started!");

	// init Super Request Handler (SRH)
	SRH_init();
	udbP("Super Request Handler intiated!");

	// init thread system
	u_thread_initsys_();
	udbP("thread system intiated!");

	// init vfs
	vfs_init();
	// create common vfs directories
    vfs_create_directory("/", "devices");
    vfs_create_directory("/devices", "storage");
    vfs_create_directory("/devices", "gpio");
    vfs_create_directory("/devices", "uart");
    vfs_create_directory("/devices", "hardwareRNG");

    vfs_create_directory("/", "mounts");
 
    vfs_create_directory("/", "uOS");
    vfs_create_directory("/uOS", "info");
    vfs_create_directory("/uOS/info", "aarch64");

	// init uobject
	uobject_init_uobject_tables();

	emmc_init();

	udbP("SD init...");
	int sd_init_time_out = 50;
	while (emmc_init_sd_card() != SUCCESS)
	{
		udbP("SD init failed! Retraying...");
		sd_init_time_out--;
		if(sd_init_time_out == 0){
			break;
		}
	}
	
	if(sd_init_time_out != 0){
		udbP("SD init successful!");
		uobject_ref emmc_storage_device = vfs_get_device_ref("/devices/storage/emmc0");
		
		/* not used */
		/*
		if(format_sd_gpt_with_pre_partitions(emmc_storage_device) == SUCCESS){
			uart_print("GPT partitions created!\n");

			partition_info parts[10];
			if(get_partition_from_device(emmc_storage_device, parts, 10) == SUCCESS){
				for(int i = 0; i < 10; i++){
					if(!strcmp(parts[i].name, "uBOOT")){
						if(create_fat32_partition(parts[i], emmc_storage_device) == SUCCESS){
							uart_print("uBOOT FAT32 partition created!\n");
						}else{
							uart_print(" Failed to create uBOOT FAT32 partition!\n");
						}
					}else if(!strcmp(parts[i].name, "uOSUFS")){
						if(create_fat32_partition(parts[i], emmc_storage_device) == SUCCESS){
							uart_print("uOSUFS FAT32 partition created!\n");
						}else{
							uart_print(" Failed to create uOSUFS FAT32 partition!\n");
						}
					}
				}
			}else{
				uart_print("FAT32 partition creations failed!\n");
			}

		}else{
			uart_print("GPT partition creation failed!\n");
		}
		*/

		// detect & mount partitions
		if(mount_all_partitions(emmc_storage_device) == 0){
			udbP("No any mountable partition found!");

			udbP("No boot partition available!");
			udbP("dead end. standby...");
			while (true){}
		}

#ifdef CONFIG_UBOOT_PI4
		UBOOT_MAIN(false);

		udbP("dead end. standby...");
		while (true){}
#endif

	}else{
		udbP("SD init failed!");

		udbP("No boot device available!");
		udbP("dead end. standby...");
		while (true){}
	}

	
	// mmu is off here

	// calculate kernel section sizes
	size_t _kernel_text_size_ = _kernel_text_end_ - _kernel_text_start_;
	size_t _kernel_rodata_size_ = _kernel_rodata_end_ - _kernel_rodata_start_;
	size_t _kernel_data_size_ = _kernel_data_end_ - _kernel_data_start_;
	size_t _kernel_bss_size_ = _kernel_bss_end_ - _kernel_bss_start_;

	// map kernel text
	mmu_map_range(_kernel_text_start_, _kernel_text_start_, _kernel_text_size_, PTE_PRESET_KERNEL_EXECUTABLE, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map kernel bss
	mmu_map_range(_kernel_bss_start_, _kernel_bss_start_, _kernel_bss_size_, PTE_PRESET_KERNEL_DATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map kernel data
	mmu_map_range(_kernel_data_start_, _kernel_data_start_, _kernel_data_size_, PTE_PRESET_KERNEL_DATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map kernel rodata
	mmu_map_range(_kernel_rodata_start_, _kernel_rodata_start_, _kernel_rodata_size_, PTE_PRESET_KERNEL_RODATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map kernel stack
	mmu_map_range(_kernel_stack_start_pa_ptr_, _kernel_stack_start_pa_ptr_, _kernel_stack_end_pa_ptr_ - _kernel_stack_start_pa_ptr_, PTE_PRESET_KERNEL_DATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map all of pageable memory
	mmu_map_range(mem, mem, mem_end - mem, PTE_PRESET_KERNEL_DATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map all of pageable video memory
	mmu_map_range(vmem, vmem, vmem_end - vmem, PTE_PRESET_KERNEL_DATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// Main peripherals (GPIO, UART, SPI, I2C, etc.)
	// Base: 0xFE000000, Size: ~16MB
	mmu_map_range(0xFE000000, 0xFE000000, 0x1000000, PTE_PRESET_KERNEL_MMIO, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// PCIe controller registers
	// Base: 0xFD500000
	mmu_map_range(0xFD500000, 0xFD500000, 0xF0000, PTE_PRESET_KERNEL_MMIO, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// GIC-400 (Interrupt Controller)
	// Base: 0xFF840000
	mmu_map_range(0xFF840000, 0xFF840000, 0xF0000, PTE_PRESET_KERNEL_MMIO, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// Local peripherals (ARM timer, local interrupts)
	// Base: 0xFF800000
	mmu_map_range(0xFF800000, 0xFF800000, 0x40000, PTE_PRESET_KERNEL_MMIO, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// also map kernel stuff to high va

	// map kernel text
	mmu_map_range(UOS_TTBR1_MIN + _kernel_text_start_, _kernel_text_start_, _kernel_text_size_, PTE_PRESET_KERNEL_EXECUTABLE, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map kernel bss
	mmu_map_range(UOS_TTBR1_MIN + _kernel_bss_start_, _kernel_bss_start_, _kernel_bss_size_, PTE_PRESET_KERNEL_DATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map kernel data
	mmu_map_range(UOS_TTBR1_MIN + _kernel_data_start_, _kernel_data_start_, _kernel_data_size_, PTE_PRESET_KERNEL_DATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map kernel rodata
	mmu_map_range(UOS_TTBR1_MIN + _kernel_rodata_start_, _kernel_rodata_start_, _kernel_rodata_size_, PTE_PRESET_KERNEL_RODATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// map kernel stack
	mmu_map_range(UOS_TTBR1_MIN + _kernel_stack_start_pa_ptr_, _kernel_stack_start_pa_ptr_, _kernel_stack_end_pa_ptr_ - _kernel_stack_start_pa_ptr_, PTE_PRESET_KERNEL_DATA, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// enable mmu

	uart_print("ttbr0: 0x");
	uart_print_hex64(get_mmu_ctx(UOS_KERNEL_THREAD_ID)->L0_ttbr0);
	uart_print(" ttbr1: 0x");
	uart_print_hex64(get_mmu_ctx(UOS_KERNEL_THREAD_ID)->L0_ttbr1);
	uart_print("\n");

	uart_print("Enabling mmu...\n");
	mmu_setup(); // setup mmu registers

	mmu_switch_ttbr(get_mmu_ctx(UOS_KERNEL_THREAD_ID));
	mmu_barrier();
	mmu_flush_tlb();

	mmu_enable();

	uart_print("Mmu enabled!\n");

	// try to jump to high va kernel
	uint64_t high_va_offset = UOS_TTBR1_MIN;

	asm volatile(
		"add sp, sp, %0\n"
		"add x29, x29, %0\n"
		"adr x0, 1f\n"
		"add x0, x0, %0\n"
		"br x0\n"
		"1:\n"
		:
		: "r"(high_va_offset)
		: "x0", "memory");

	// reset vbar
	vbar_set(UOS_TTBR1_MIN + _high_va_el1_vectors_);

	uart_print("We are in high va! \nPC: 0x");
	uart_print_hex64(read_pc());
	uart_print("\nSP: 0x");
	uart_print_hex64(read_sp());
	uart_print("\nLR: 0x");
	uart_print_hex64(read_lr());
	uart_print("\n");

	// now we are in high va kernel

	uart_print("Unmapping old low va\n");
	// unmap old pa=va kernel bss/code/stack region
	
	// unmap low va kernel text
	mmu_unmap_range(_kernel_text_start_, _kernel_text_size_, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// unmap low va kernel bss
	mmu_unmap_range(_kernel_bss_start_, _kernel_bss_size_, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// unmap low va kernel data
	mmu_unmap_range(_kernel_data_start_, _kernel_data_size_, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// unmap low va kernel rodata
	mmu_unmap_range(_kernel_rodata_start_, _kernel_rodata_size_, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	// unmap low va kernel stack
	mmu_unmap_range(_kernel_stack_start_pa_ptr_, _kernel_stack_end_pa_ptr_ - _kernel_stack_start_pa_ptr_, get_mmu_ctx(UOS_KERNEL_THREAD_ID));

	uart_print("MMU enabled successfuly!\n");

	// reinit Super Request Handler (SRH) because handler addresses are changed
	SRH_init();

	uart_print("Super Request Handler reintiated!\n");

	uart_print("EL: ");
	uart_print_dec(u_arm_current_el_());
	uart_print("\n");

	delay_ms(1000);

	uart_print("inf wait\n");

	while (true)
		; // wait here

	/*
		lcd_init();
	lcd_clear_screen(0xffff);

	lcd_clear_screen(P565(255, 0, 255));
*/
	char *usrinp = (char *)kmalloc(300);
	*usrinp = '\0';

	char *terinp = (char *)kmalloc(300);
	*terinp = '\0';

	// test stuff
	void *ptr = NULL;
	void *oPtr = ptr;

	uart_print("kernel loop start\n");
	while (1)
	{
		if (uart_available())
		{
			uart_input(terinp, 300);

			if (!strcmp(terinp, "print"))
			{
				uart_print("OK!\n");
			}
			else if (!strcmp(terinp, "tTest"))
			{
				uart_print("Creating threads!\n");
				u_thread_create(t1, 10, 1);
				uart_print("OK! 1\n");
				u_thread_create(t2, 10, 1);
				uart_print("OK! 2\n");
				uart_print("Threads created!\n");
			}
			else if (!strcmp(terinp, "cause_mem_exception"))
			{
				uart_print("Causing access exception...\n");
				((char *)((uint64_t)(-1)))[0] = 'E';
			}
			else if (!strcmp(terinp, "ufs_format"))
			{
				uart_print("Formating sd...\n");
				uart_print("SD UFS formated!\n");
			}
			else if (!strcmp(terinp, "ufs_init"))
			{
			}
			else if (!strcmp(terinp, "mstat"))
			{
				udb();
			}
			else if (!strcmp(terinp, "sdinit"))
			{
				uart_print("Disabled\n");
			}

			else
			{
				uart_print(terinp);
				uart_print(" -> Unknown interrupt command!\n");
			}
		}

		//run threads with 128 ctx switch max
		//u_thread_run_threads_(128);

		// process SuperRH requests
		SRH_process_requests();
	}

	while (1)
		;
}
