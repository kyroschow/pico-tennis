// ################## BEGIN AI-GENERATED CODE ##################
#pragma once
#include "pico/stdlib.h"
typedef int dma_channel_config;
typedef struct { struct { volatile uint32_t read_addr; } ch[16]; } dma_hw_t;
static dma_hw_t host_dma;
#define dma_hw (&host_dma)
#define DMA_SIZE_8 0
#define DMA_SIZE_32 2
#define DREQ_PIO0_TX2 0
#define dma_claim_unused_channel(x) 0
#define dma_channel_get_default_config(c) 0
#define channel_config_set_chain_to(...) ((void)0)
#define channel_config_set_dreq(...) ((void)0)
#define channel_config_set_high_priority(...) ((void)0)
#define channel_config_set_read_increment(...) ((void)0)
#define channel_config_set_ring(...) ((void)0)
#define channel_config_set_transfer_data_size(...) ((void)0)
#define channel_config_set_write_increment(...) ((void)0)
#define dma_channel_configure(...) ((void)0)
#define dma_start_channel_mask(...) ((void)0)
// ################### END AI-GENERATED CODE ###################
