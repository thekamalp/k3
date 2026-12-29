// k3 graphics library
// functions to load and save ktx2 image files
#pragma once

extern k3image_file_handler_t k3KTX2Handler;

void K3CALLBACK k3ktx2_LoadHeaderInfo(FILE* file_handle,
    uint32_t* width, uint32_t* height, uint32_t* depth, k3fmt* format);

void K3CALLBACK k3ktx2_LoadData(FILE* file_handle, uint32_t pitch, uint32_t slice_pitch, void* data);

void K3CALLBACK k3ktx2_SaveData(FILE* file_handle,
    uint32_t width, uint32_t height, uint32_t depth,
    uint32_t pitch, uint32_t slice_pitch, k3fmt format,
    const void* data);

uint32_t K3CALLBACK k3ktx2_LoadHeaderInfoFromMem(void* mem, uint32_t mem_size,
    uint32_t* width, uint32_t* height, uint32_t* depth, k3fmt* format);

void K3CALLBACK k3ktx2_LoadDataFromMem(void* mem, uint32_t mem_size, uint32_t pitch, uint32_t slice_pitch, void* data);

