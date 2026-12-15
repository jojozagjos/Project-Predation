// Single translation unit that owns the stb implementations used by the engine
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

// Reading, for textures that arrive inside a downloaded model
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
