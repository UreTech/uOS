#ifndef UCONFIG_H
#define UCONFIG_H

#define CONFIG_UBOOT_PI4 // boot loader config for pi4
// #define CONFIG_uOS_KERNEL_PI4 // üOS kernel config for pi4

#if defined(CONFIG_UBOOT_PI4) && defined(CONFIG_uOS_KERNEL_PI4)
    #error ONLY ONE CONFIG SHOULD BE SELECTED!
#elif !(defined(CONFIG_UBOOT_PI4) || defined(CONFIG_uOS_KERNEL_PI4))
    #error A CONFIG SHOULD BE SELECTED!
#endif

#endif