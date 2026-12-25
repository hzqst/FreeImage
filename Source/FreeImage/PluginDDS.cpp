// ==========================================================
// DDS Loader
//
// Design and implementation by
// - Volker Gärtner (volkerg@gmx.at)
// - Sherman Wilcox
// - Hervé Drolon (drolon@infonie.fr)
//
// This file is part of FreeImage 3
//
// COVERED CODE IS PROVIDED UNDER THIS LICENSE ON AN "AS IS" BASIS, WITHOUT WARRANTY
// OF ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING, WITHOUT LIMITATION, WARRANTIES
// THAT THE COVERED CODE IS FREE OF DEFECTS, MERCHANTABLE, FIT FOR A PARTICULAR PURPOSE
// OR NON-INFRINGING. THE ENTIRE RISK AS TO THE QUALITY AND PERFORMANCE OF THE COVERED
// CODE IS WITH YOU. SHOULD ANY COVERED CODE PROVE DEFECTIVE IN ANY RESPECT, YOU (NOT
// THE INITIAL DEVELOPER OR ANY OTHER CONTRIBUTOR) ASSUME THE COST OF ANY NECESSARY
// SERVICING, REPAIR OR CORRECTION. THIS DISCLAIMER OF WARRANTY CONSTITUTES AN ESSENTIAL
// PART OF THIS LICENSE. NO USE OF ANY COVERED CODE IS AUTHORIZED HEREUNDER EXCEPT UNDER
// THIS DISCLAIMER.
//
// Use at your own risk!
// ==========================================================

#include "FreeImage.h"
#include "Utilities.h"

// Block decoders for BC1 to BC7 (https://github.com/iOrange/bcdec, MIT or public domain)
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "bcdec/bcdec.h"

// ----------------------------------------------------------
//   Definitions for the RGB 444 format
// ----------------------------------------------------------
#define FI16_444_RED_MASK	0x0F00
#define FI16_444_GREEN_MASK	0x00F0
#define FI16_444_BLUE_MASK	0x000F
#define FI16_444_RED_SHIFT		8
#define FI16_444_GREEN_SHIFT	4
#define FI16_444_BLUE_SHIFT		0

// ----------------------------------------------------------
//   Definitions for RGB16 handling
// ----------------------------------------------------------

/**
The list of possible 16-bit formats
*/
typedef enum {
	RGB_UNKNOWN = -1,
	RGB444 = 1,
	RGB555 = 2,
	RGB565 = 3
} DDSFormat16;

/**
Get the 16-bit format of an image
@param dwRBitMask Red mask
@param dwGBitMask Green mask
@param dwBBitMask Blue mask
@return Returns the 16-bit format or RGB_UNKNOWN
*/
static inline DDSFormat16
GetRGB16Format(DWORD dwRBitMask, DWORD dwGBitMask, DWORD dwBBitMask) {
	if ((dwRBitMask == FI16_444_RED_MASK) && (dwGBitMask == FI16_444_GREEN_MASK) && (dwBBitMask == FI16_444_BLUE_MASK)) {
		return RGB444;
	}
	if ((dwRBitMask == FI16_555_RED_MASK) && (dwGBitMask == FI16_555_GREEN_MASK) && (dwBBitMask == FI16_555_BLUE_MASK)) {
		return RGB555;
	}
	if ((dwRBitMask == FI16_565_RED_MASK) && (dwGBitMask == FI16_565_GREEN_MASK) && (dwBBitMask == FI16_565_BLUE_MASK)) {
		return RGB565;
	}

	return RGB_UNKNOWN;
}

/**
Convert a 16-bit RGB line to a 24-bit RGB line
@param target 24-bit Destination line
@param source 16-bit Source line
@param format 16-bit format
@param width_in_pixels Size of the line in pixels
*/
static void 
ConvertLine16To24(BYTE *target, const WORD *source, DDSFormat16 format, int width_in_pixels) {

	// convert from RGB 16-bit to RGB 24-bit
	switch (format) {
		case RGB444:
			for (int cols = 0; cols < width_in_pixels; cols++) {
				// extract source RGB444 pixel, set to 24-bit target
				target[FI_RGBA_BLUE] = (BYTE)((((source[cols] & FI16_444_BLUE_MASK) >> FI16_444_BLUE_SHIFT) * 0xFF) / 0x0F);
				target[FI_RGBA_GREEN] = (BYTE)((((source[cols] & FI16_444_GREEN_MASK) >> FI16_444_GREEN_SHIFT) * 0xFF) / 0x0F);
				target[FI_RGBA_RED] = (BYTE)((((source[cols] & FI16_444_RED_MASK) >> FI16_444_RED_SHIFT) * 0xFF) / 0x0F);
				target += 3;
			}
			break;

		case RGB555:
			for (int cols = 0; cols < width_in_pixels; cols++) {
				target[FI_RGBA_RED] = (BYTE)((((source[cols] & FI16_555_RED_MASK) >> FI16_555_RED_SHIFT) * 0xFF) / 0x1F);
				target[FI_RGBA_GREEN] = (BYTE)((((source[cols] & FI16_555_GREEN_MASK) >> FI16_555_GREEN_SHIFT) * 0xFF) / 0x1F);
				target[FI_RGBA_BLUE] = (BYTE)((((source[cols] & FI16_555_BLUE_MASK) >> FI16_555_BLUE_SHIFT) * 0xFF) / 0x1F);
				target += 3;
			}
			break;

		case RGB565:
			for (int cols = 0; cols < width_in_pixels; cols++) {
				target[FI_RGBA_RED] = (BYTE)((((source[cols] & FI16_565_RED_MASK) >> FI16_565_RED_SHIFT) * 0xFF) / 0x1F);
				target[FI_RGBA_GREEN] = (BYTE)((((source[cols] & FI16_565_GREEN_MASK) >> FI16_565_GREEN_SHIFT) * 0xFF) / 0x3F);
				target[FI_RGBA_BLUE] = (BYTE)((((source[cols] & FI16_565_BLUE_MASK) >> FI16_565_BLUE_SHIFT) * 0xFF) / 0x1F);
				target += 3;
			}
			break;

		default:
			break;
	}
}

// Alpha masks of the 16-bit formats, RGB565 has none
#define DDS_4444_ALPHA_MASK	0xF000
#define DDS_1555_ALPHA_MASK	0x8000

/**
Convert a 16-bit line with alpha to a 32-bit line
@param target 32-bit destination line
@param source 16-bit source line
@param format 16-bit format, RGB444 or RGB555
@param width_in_pixels Size of the line in pixels
*/
static void
ConvertLine16To32(BYTE *target, const WORD *source, DDSFormat16 format, int width_in_pixels) {
	for (int cols = 0; cols < width_in_pixels; cols++) {
		ConvertLine16To24(target, source + cols, format, 1);
		if (format == RGB444) {
			target[FI_RGBA_ALPHA] = (BYTE)(((source[cols] >> 12) * 0xFF) / 0x0F);
		} else {
			target[FI_RGBA_ALPHA] = (source[cols] & DDS_1555_ALPHA_MASK) ? 0xFF : 0x00;
		}
		target += 4;
	}
}

// ----------------------------------------------------------
//   Definitions for the DDS format
// ----------------------------------------------------------

#ifdef _WIN32
#pragma pack(push, 1)
#else
#pragma pack(1)
#endif

/**
DDS_PIXELFORMAT structure
*/
typedef struct tagDDPIXELFORMAT {
	/**
	Size of this structure (must be 32)
	*/
	DWORD dwSize;
	/**
	Values which indicate what type of data is in the surface, see DDPF_*
	*/
	DWORD dwFlags;
	/**
	Four-character codes for specifying compressed or custom formats. Possible values include: DXT1, DXT2, DXT3, DXT4, or DXT5. 
	A FourCC of DX10 indicates the prescense of the DDS_HEADER_DXT10 extended header, and the dxgiFormat member of that structure 
	indicates the true format. When using a four-character code, dwFlags must include DDPF_FOURCC.
	*/
	DWORD dwFourCC;
	/**
    Number of bits in an RGB (possibly including alpha) format. Valid when dwFlags includes DDPF_RGB, DDPF_LUMINANCE, or DDPF_YUV.
	*/
	DWORD dwRGBBitCount;	//! Total number of bits for RGB formats
	/**
	Red (or luminance or Y) mask for reading color data. For instance, given the A8R8G8B8 format, the red mask would be 0x00ff0000.
	*/
	DWORD dwRBitMask;
	/**
	Green (or U) mask for reading color data. For instance, given the A8R8G8B8 format, the green mask would be 0x0000ff00.
	*/
	DWORD dwGBitMask;
	/**
	Blue (or V) mask for reading color data. For instance, given the A8R8G8B8 format, the blue mask would be 0x000000ff.
	*/
	DWORD dwBBitMask;
	/**
	Alpha mask for reading alpha data. dwFlags must include DDPF_ALPHAPIXELS or DDPF_ALPHA. 
	For instance, given the A8R8G8B8 format, the alpha mask would be 0xff000000.
	*/
	DWORD dwRGBAlphaBitMask;
} DDPIXELFORMAT;

/** DIRECTDRAW PIXELFORMAT FLAGS */
enum {
	/** Texture contains alpha data; dwRGBAlphaBitMask contains valid data. */
	DDPF_ALPHAPIXELS = 0x1,
	/** Used in some older DDS files for alpha channel only uncompressed data (dwRGBBitCount contains the alpha channel bitcount; dwABitMask contains valid data) */
	DDPF_ALPHA = 0x2,
	/** Texture contains compressed RGB data; dwFourCC contains valid data. */
	DDPF_FOURCC = 0x4,
	/** Texture contains uncompressed RGB data; dwRGBBitCount and the RGB masks (dwRBitMask, dwGBitMask, dwBBitMask) contain valid data. */
	DDPF_RGB = 0x40,
	/**
	Used in some older DDS files for YUV uncompressed data (dwRGBBitCount contains the YUV bit count; 
	dwRBitMask contains the Y mask, dwGBitMask contains the U mask, dwBBitMask contains the V mask)
	*/
	DDPF_YUV = 0x200,
	/**
	Used in some older DDS files for single channel color uncompressed data (dwRGBBitCount contains the luminance channel bit count; 
	dwRBitMask contains the channel mask). Can be combined with DDPF_ALPHAPIXELS for a two channel DDS file.
	*/
	DDPF_LUMINANCE = 0x20000
};

typedef struct tagDDCAPS2 {
	DWORD dwCaps1;	//! zero or more of the DDSCAPS_* members
	DWORD dwCaps2;	//! zero or more of the DDSCAPS2_* members
	DWORD dwReserved[2];
} DDCAPS2;

/**
DIRECTDRAWSURFACE CAPABILITY FLAGS
*/
enum {
	/** Alpha only surface */
	DDSCAPS_ALPHA = 0x00000002,
	/**
	Optional; must be used on any file that contains more than one surface 
	(a mipmap, a cubic environment map, or mipmapped volume texture).
	*/
	DDSCAPS_COMPLEX	= 0x8,
	/** Used as texture (should always be set) */
	DDSCAPS_TEXTURE	= 0x1000,
	/**
	Optional; should be used for a mipmap.
	*/
	DDSCAPS_MIPMAP	= 0x400000
};

/**
Additional detail about the surfaces stored.
*/
enum {
	DDSCAPS2_CUBEMAP			= 0x200,	//! Required for a cube map.
	DDSCAPS2_CUBEMAP_POSITIVEX	= 0x400,	//! Required when these surfaces are stored in a cube map.
	DDSCAPS2_CUBEMAP_NEGATIVEX	= 0x800,	//! Required when these surfaces are stored in a cube map.
	DDSCAPS2_CUBEMAP_POSITIVEY	= 0x1000,	//! Required when these surfaces are stored in a cube map.
	DDSCAPS2_CUBEMAP_NEGATIVEY	= 0x2000,	//! Required when these surfaces are stored in a cube map.
	DDSCAPS2_CUBEMAP_POSITIVEZ	= 0x4000,	//! Required when these surfaces are stored in a cube map.
	DDSCAPS2_CUBEMAP_NEGATIVEZ	= 0x8000,	//! Required when these surfaces are stored in a cube map.
	DDSCAPS2_VOLUME				= 0x200000	//! Required for a volume texture.
};

/**
DDS_HEADER structure
*/
typedef struct tagDDSURFACEDESC2 {
	/**	Size of structure. This member must be set to 124 */
	DWORD dwSize;
	/** Combination of the DDSD_* flags */
	DWORD dwFlags;
	/**	Surface height (in pixels) */
	DWORD dwHeight;
	/**	Surface width (in pixels) */
	DWORD dwWidth;
	/**
	The pitch or number of bytes per scan line in an uncompressed texture; 
	the total number of bytes in the top level texture for a compressed texture. 
	For information about how to compute the pitch, see the DDS File Layout section of the Programming Guide for DDS.
	*/
	DWORD dwPitchOrLinearSize;
	/**	Depth of a volume texture (in pixels), otherwise unused */
	DWORD dwDepth;
	/**	Number of mipmap levels, otherwise unused */
	DWORD dwMipMapCount;
	/** Unused */
	DWORD dwReserved1[11];
	/** The pixel format(see DDS_PIXELFORMAT). */
	DDPIXELFORMAT ddspf;
	/** Specifies the complexity of the surfaces stored. */
	DDCAPS2 ddsCaps;
	DWORD dwReserved2;
} DDSURFACEDESC2;

/**
Flags to indicate which members contain valid data. 
*/
enum {
	DDSD_CAPS = 0x1,			//! Required in every .dds file
	DDSD_HEIGHT = 0x2,			//! Required in every .dds file
	DDSD_WIDTH = 0x4,			//! Required in every .dds file
	DDSD_PITCH = 0x8,			//! Required when pitch is provided for an uncompressed texture
	DDSD_ALPHABITDEPTH = 0x80,	//! unknown use
	DDSD_PIXELFORMAT = 0x1000,	//! Required in every .dds file
	DDSD_MIPMAPCOUNT = 0x20000,	//! Required in a mipmapped texture
	DDSD_LINEARSIZE = 0x80000,	//! Required when pitch is provided for a compressed texture
	DDSD_DEPTH = 0x800000		//! Required in a depth texture
};

typedef struct tagDDSHEADER {
	DWORD dwMagic;			//! FOURCC: "DDS "
	DDSURFACEDESC2 surfaceDesc;
} DDSHEADER;

/**
DDS_HEADER_DXT10 structure, follows DDSHEADER when dwFourCC is DX10
*/
typedef struct tagDDSHEADERDXT10 {
	DWORD dxgiFormat;			//! see DDSDXGIFormat
	DWORD resourceDimension;	//! see DDS_DIMENSION_*
	DWORD miscFlag;
	DWORD arraySize;
	DWORD miscFlags2;
} DDSHEADERDXT10;

enum {
	DDS_DIMENSION_TEXTURE2D = 3
};

/**
The DXGI_FORMAT values the loader supports. The sRGB formats hold the same bits as the others.
*/
enum DDSDXGIFormat {
	DDS_DXGI_R8G8B8A8_UNORM = 28,
	DDS_DXGI_R8G8B8A8_UNORM_SRGB = 29,
	DDS_DXGI_BC1_UNORM = 71,
	DDS_DXGI_BC1_UNORM_SRGB = 72,
	DDS_DXGI_BC2_UNORM = 74,
	DDS_DXGI_BC2_UNORM_SRGB = 75,
	DDS_DXGI_BC3_UNORM = 77,
	DDS_DXGI_BC3_UNORM_SRGB = 78,
	DDS_DXGI_BC4_UNORM = 80,
	DDS_DXGI_BC5_UNORM = 83,
	DDS_DXGI_B8G8R8A8_UNORM = 87,
	DDS_DXGI_B8G8R8X8_UNORM = 88,
	DDS_DXGI_B8G8R8A8_UNORM_SRGB = 91,
	DDS_DXGI_B8G8R8X8_UNORM_SRGB = 93,
	DDS_DXGI_BC6H_UF16 = 95,
	DDS_DXGI_BC6H_SF16 = 96,
	DDS_DXGI_BC7_UNORM = 98,
	DDS_DXGI_BC7_UNORM_SRGB = 99
};

#define MAKEFOURCC(ch0, ch1, ch2, ch3) \
	((DWORD)(BYTE)(ch0) | ((DWORD)(BYTE)(ch1) << 8) |   \
    ((DWORD)(BYTE)(ch2) << 16) | ((DWORD)(BYTE)(ch3) << 24 ))

#define FOURCC_DXT1	MAKEFOURCC('D','X','T','1')
#define FOURCC_DXT2	MAKEFOURCC('D','X','T','2')
#define FOURCC_DXT3	MAKEFOURCC('D','X','T','3')
#define FOURCC_DXT4	MAKEFOURCC('D','X','T','4')
#define FOURCC_DXT5	MAKEFOURCC('D','X','T','5')
#define FOURCC_ATI1	MAKEFOURCC('A','T','I','1')
#define FOURCC_BC4U	MAKEFOURCC('B','C','4','U')
#define FOURCC_ATI2	MAKEFOURCC('A','T','I','2')
#define FOURCC_BC5U	MAKEFOURCC('B','C','5','U')
#define FOURCC_DX10	MAKEFOURCC('D','X','1','0')

#ifdef _WIN32
#	pragma pack(pop)
#else
#	pragma pack()
#endif

// ----------------------------------------------------------
//   Internal functions
// ----------------------------------------------------------
#ifdef FREEIMAGE_BIGENDIAN
static void
SwapHeader(DDSHEADER *header) {
	SwapLong(&header->dwMagic);
	SwapLong(&header->surfaceDesc.dwSize);
	SwapLong(&header->surfaceDesc.dwFlags);
	SwapLong(&header->surfaceDesc.dwHeight);
	SwapLong(&header->surfaceDesc.dwWidth);
	SwapLong(&header->surfaceDesc.dwPitchOrLinearSize);
	SwapLong(&header->surfaceDesc.dwDepth);
	SwapLong(&header->surfaceDesc.dwMipMapCount);
	for(int i=0; i<11; i++) {
		SwapLong(&header->surfaceDesc.dwReserved1[i]);
	}
	SwapLong(&header->surfaceDesc.ddspf.dwSize);
	SwapLong(&header->surfaceDesc.ddspf.dwFlags);
	SwapLong(&header->surfaceDesc.ddspf.dwFourCC);
	SwapLong(&header->surfaceDesc.ddspf.dwRGBBitCount);
	SwapLong(&header->surfaceDesc.ddspf.dwRBitMask);
	SwapLong(&header->surfaceDesc.ddspf.dwGBitMask);
	SwapLong(&header->surfaceDesc.ddspf.dwBBitMask);
	SwapLong(&header->surfaceDesc.ddspf.dwRGBAlphaBitMask);
	SwapLong(&header->surfaceDesc.ddsCaps.dwCaps1);
	SwapLong(&header->surfaceDesc.ddsCaps.dwCaps2);
	SwapLong(&header->surfaceDesc.ddsCaps.dwReserved[0]);
	SwapLong(&header->surfaceDesc.ddsCaps.dwReserved[1]);
	SwapLong(&header->surfaceDesc.dwReserved2);
}

static void
SwapHeaderDXT10(DDSHEADERDXT10 *header) {
	SwapLong(&header->dxgiFormat);
	SwapLong(&header->resourceDimension);
	SwapLong(&header->miscFlag);
	SwapLong(&header->arraySize);
	SwapLong(&header->miscFlags2);
}
#endif

// ==========================================================

/**
Block compressed formats
*/
typedef enum {
	DDS_BLOCK_UNKNOWN = 0,
	DDS_BLOCK_BC1,
	DDS_BLOCK_BC2,
	DDS_BLOCK_BC3,
	DDS_BLOCK_BC4,
	DDS_BLOCK_BC5,
	DDS_BLOCK_BC6H_UF16,
	DDS_BLOCK_BC6H_SF16,
	DDS_BLOCK_BC7
} DDSBlockFormat;

/** Masks of the first four bytes of a pixel */
#define DDS_LOW_MASK		0x000000FF
#define DDS_MIDDLE_MASK		0x0000FF00
#define DDS_HIGH_MASK		0x00FF0000
#define DDS_ALPHA_MASK		0xFF000000

/** Width and height of a block in pixels */
#define DDS_BLOCK_SIZE		4
/** Size of a BC1 or BC4 block, and of a block of the other formats, in bytes */
#define DDS_SMALL_BLOCK_BYTES	8
#define DDS_LARGE_BLOCK_BYTES	16

/**
Get the block format of a FourCC
*/
static DDSBlockFormat
GetFourCCBlockFormat(DWORD dwFourCC) {
	switch (dwFourCC) {
		case FOURCC_DXT1:
			return DDS_BLOCK_BC1;
		case FOURCC_DXT3:
			return DDS_BLOCK_BC2;
		case FOURCC_DXT5:
			return DDS_BLOCK_BC3;
		case FOURCC_ATI1:
		case FOURCC_BC4U:
			return DDS_BLOCK_BC4;
		case FOURCC_ATI2:
		case FOURCC_BC5U:
			return DDS_BLOCK_BC5;
		default:
			return DDS_BLOCK_UNKNOWN;
	}
}

/**
Get the block format of a DXGI format
*/
static DDSBlockFormat
GetDXGIBlockFormat(DWORD dxgiFormat) {
	switch (dxgiFormat) {
		case DDS_DXGI_BC1_UNORM:
		case DDS_DXGI_BC1_UNORM_SRGB:
			return DDS_BLOCK_BC1;
		case DDS_DXGI_BC2_UNORM:
		case DDS_DXGI_BC2_UNORM_SRGB:
			return DDS_BLOCK_BC2;
		case DDS_DXGI_BC3_UNORM:
		case DDS_DXGI_BC3_UNORM_SRGB:
			return DDS_BLOCK_BC3;
		case DDS_DXGI_BC4_UNORM:
			return DDS_BLOCK_BC4;
		case DDS_DXGI_BC5_UNORM:
			return DDS_BLOCK_BC5;
		case DDS_DXGI_BC6H_UF16:
			return DDS_BLOCK_BC6H_UF16;
		case DDS_DXGI_BC6H_SF16:
			return DDS_BLOCK_BC6H_SF16;
		case DDS_DXGI_BC7_UNORM:
		case DDS_DXGI_BC7_UNORM_SRGB:
			return DDS_BLOCK_BC7;
		default:
			return DDS_BLOCK_UNKNOWN;
	}
}

/**
Tell whether the color channels of a 24- or 32-bit format are its first three bytes, in RGB or BGR order
*/
static BOOL
IsRGB8Format(const DDPIXELFORMAT *ddspf) {
	const BOOL bRGB = (ddspf->dwRBitMask == DDS_LOW_MASK) && (ddspf->dwBBitMask == DDS_HIGH_MASK);
	const BOOL bBGR = (ddspf->dwRBitMask == DDS_HIGH_MASK) && (ddspf->dwBBitMask == DDS_LOW_MASK);

	return (ddspf->dwGBitMask == DDS_MIDDLE_MASK) && (bRGB || bBGR);
}

/**
Tell whether an uncompressed format has an alpha channel the loader reads
*/
static BOOL
HasAlphaChannel(const DDPIXELFORMAT *ddspf, DDSFormat16 format16) {
	if ((ddspf->dwFlags & DDPF_ALPHAPIXELS) != DDPF_ALPHAPIXELS) {
		return FALSE;
	}
	switch (format16) {
		case RGB444:
			return ddspf->dwRGBAlphaBitMask == DDS_4444_ALPHA_MASK;
		case RGB555:
			return ddspf->dwRGBAlphaBitMask == DDS_1555_ALPHA_MASK;
		case RGB565:
			return FALSE;
		default:
			return ddspf->dwRGBBitCount == 32;
	}
}

/**
Get the pixel format of an uncompressed DXGI format
@return Returns FALSE if the format is not supported
*/
static BOOL
GetDXGIPixelFormat(DWORD dxgiFormat, DDPIXELFORMAT *ddspf) {
	BOOL bRedFirst = FALSE;
	BOOL bAlpha = TRUE;

	switch (dxgiFormat) {
		case DDS_DXGI_R8G8B8A8_UNORM:
		case DDS_DXGI_R8G8B8A8_UNORM_SRGB:
			bRedFirst = TRUE;
			break;
		case DDS_DXGI_B8G8R8A8_UNORM:
		case DDS_DXGI_B8G8R8A8_UNORM_SRGB:
			break;
		case DDS_DXGI_B8G8R8X8_UNORM:
		case DDS_DXGI_B8G8R8X8_UNORM_SRGB:
			bAlpha = FALSE;
			break;
		default:
			return FALSE;
	}

	ddspf->dwFlags = DDPF_RGB | (bAlpha ? DDPF_ALPHAPIXELS : 0);
	ddspf->dwRGBBitCount = 32;
	ddspf->dwRBitMask = bRedFirst ? DDS_LOW_MASK : DDS_HIGH_MASK;
	ddspf->dwGBitMask = DDS_MIDDLE_MASK;
	ddspf->dwBBitMask = bRedFirst ? DDS_HIGH_MASK : DDS_LOW_MASK;
	ddspf->dwRGBAlphaBitMask = bAlpha ? DDS_ALPHA_MASK : 0;

	return TRUE;
}

/**
Decode a block
@param format Block format
@param block Compressed block
@param pixels Decoded pixels, rows top to bottom without padding: 
R bytes (BC4), RG bytes (BC5), RGB floats (BC6H) or RGBA bytes (others)
*/
static void
DecodeBlock(DDSBlockFormat format, const BYTE *block, void *pixels) {
	switch (format) {
		case DDS_BLOCK_BC1:
			bcdec_bc1(block, pixels, DDS_BLOCK_SIZE * 4);
			break;
		case DDS_BLOCK_BC2:
			bcdec_bc2(block, pixels, DDS_BLOCK_SIZE * 4);
			break;
		case DDS_BLOCK_BC3:
			bcdec_bc3(block, pixels, DDS_BLOCK_SIZE * 4);
			break;
		case DDS_BLOCK_BC4:
			bcdec_bc4(block, pixels, DDS_BLOCK_SIZE);
			break;
		case DDS_BLOCK_BC5:
			bcdec_bc5(block, pixels, DDS_BLOCK_SIZE * 2);
			break;
		case DDS_BLOCK_BC6H_UF16:
		case DDS_BLOCK_BC6H_SF16:
			// the pitch is a number of floats
			bcdec_bc6h_float(block, pixels, DDS_BLOCK_SIZE * 3, format == DDS_BLOCK_BC6H_SF16);
			break;
		case DDS_BLOCK_BC7:
			bcdec_bc7(block, pixels, DDS_BLOCK_SIZE * 4);
			break;
		default:
			break;
	}
}

/**
Copy a row of a decoded block to a scanline
@param format Block format
@param pixels Decoded pixels of the block, see DecodeBlock
@param row Row of the block
@param scanline Destination scanline
@param x First pixel of the block in the scanline
@param count Number of pixels to copy
*/
static void
CopyBlockRow(DDSBlockFormat format, const void *pixels, int row, BYTE *scanline, int x, int count) {
	const int first = row * DDS_BLOCK_SIZE;

	switch (format) {
		case DDS_BLOCK_BC4:
			memcpy(scanline + x, (const BYTE*)pixels + first, count);
			break;
		case DDS_BLOCK_BC5: {
			const BYTE *src = (const BYTE*)pixels + first * 2;
			BYTE *dst = scanline + x * 3;
			for (int i = 0; i < count; i++) {
				dst[FI_RGBA_RED] = src[0];
				dst[FI_RGBA_GREEN] = src[1];
				dst[FI_RGBA_BLUE] = 0;
				src += 2;
				dst += 3;
			}
			break;
		}
		case DDS_BLOCK_BC6H_UF16:
		case DDS_BLOCK_BC6H_SF16:
			memcpy((FIRGBF*)scanline + x, (const float*)pixels + first * 3, count * sizeof(FIRGBF));
			break;
		default: {
			const BYTE *src = (const BYTE*)pixels + first * 4;
			BYTE *dst = scanline + x * 4;
			for (int i = 0; i < count; i++) {
				dst[FI_RGBA_RED] = src[0];
				dst[FI_RGBA_GREEN] = src[1];
				dst[FI_RGBA_BLUE] = src[2];
				dst[FI_RGBA_ALPHA] = src[3];
				src += 4;
				dst += 4;
			}
			break;
		}
	}
}

// ==========================================================
// Plugin Interface
// ==========================================================

static int s_format_id;

// ==========================================================
// Internal functions
// ==========================================================

/**
@param desc DDS_HEADER structure
@param header_only TRUE to load no pixels
@param io FreeImage IO
@param handle FreeImage handle
@return Returns NULL if the format is not supported or the file is truncated
*/
static FIBITMAP *
LoadRGB(const DDSURFACEDESC2 *desc, BOOL header_only, FreeImageIO *io, fi_handle handle) {
	FIBITMAP *dib = NULL;
	DDSFormat16 format16 = RGB_UNKNOWN;	// for 16-bit formats

	const DDPIXELFORMAT *ddspf = &(desc->ddspf);

	// it is perfectly valid for an uncompressed DDS file to have a width or height which is not a multiple of 4
	// (only the packed image formats need to be a multiple of 4)
	const int width = (int)desc->dwWidth;
	const int height = (int)desc->dwHeight;

	// check the bitdepth, then allocate a new dib
	const int bpp = (int)ddspf->dwRGBBitCount;
	if (bpp == 16) {
		// get the 16-bit format
		format16 = GetRGB16Format(ddspf->dwRBitMask, ddspf->dwGBitMask, ddspf->dwBBitMask);
		if (format16 == RGB_UNKNOWN) {
			return NULL;
		}
	}
	else if ((bpp != 24 && bpp != 32) || !IsRGB8Format(ddspf)) {
		return NULL;
	}

	const BOOL bIsTransparent = HasAlphaChannel(ddspf, format16);

	// pixels with alpha give a 32-bit dib, the others a 24-bit one
	const int dib_bpp = bIsTransparent ? 32 : 24;
	dib = FreeImage_AllocateHeader(header_only, width, height, dib_bpp, FI_RGBA_RED_MASK, FI_RGBA_GREEN_MASK, FI_RGBA_BLUE_MASK);
	if (dib == NULL || header_only) {
		return dib;
	}

	// read the file
	// -------------------------------------------------------------------------

	const int line = CalculateLine(width, bpp);
	const int filePitch = ((desc->dwFlags & DDSD_PITCH) == DDSD_PITCH) ? (int)desc->dwPitchOrLinearSize : line;
	const long delta = (filePitch > line) ? (long)filePitch - (long)line : 0;

	// the first byte of a pixel is red or blue
	const BOOL bRedFirst = (ddspf->dwRBitMask == DDS_LOW_MASK);
	const int red = bRedFirst ? 0 : 2;
	const int blue = bRedFirst ? 2 : 0;
	const int src_bytespp = bpp / 8;
	const int dst_bytespp = dib_bpp / 8;

	BYTE *pixels = (BYTE*)malloc(line * sizeof(BYTE));
	BOOL bSuccess = (pixels != NULL);

	for (int y = 0; bSuccess && y < height; y++) {
		if (y > 0 && delta > 0) {
			io->seek_proc(handle, delta, SEEK_CUR);
		}
		if (io->read_proc(pixels, 1, line, handle) != (unsigned)line) {
			bSuccess = FALSE;
			break;
		}

		BYTE *dst = FreeImage_GetScanLine(dib, height - y - 1);

		if (bpp == 16) {
#ifdef FREEIMAGE_BIGENDIAN
			for (int x = 0; x < width; x++) {
				SwapShort((WORD*)pixels + x);
			}
#endif
			if (bIsTransparent) {
				ConvertLine16To32(dst, (const WORD*)pixels, format16, width);
			} else {
				ConvertLine16To24(dst, (const WORD*)pixels, format16, width);
			}
			continue;
		}

		const BYTE *src = pixels;
		for (int x = 0; x < width; x++) {
			dst[FI_RGBA_RED] = src[red];
			dst[FI_RGBA_GREEN] = src[1];
			dst[FI_RGBA_BLUE] = src[blue];
			if (bIsTransparent) {
				dst[FI_RGBA_ALPHA] = src[3];
			}
			src += src_bytespp;
			dst += dst_bytespp;
		}
	}
	free(pixels);

	if (!bSuccess) {
		FreeImage_Unload(dib);
		return NULL;
	}

	// enable transparency
	FreeImage_SetTransparent(dib, bIsTransparent);

	return dib;
}

/**
Allocate the dib a block format decodes to
*/
static FIBITMAP *
AllocateBlockImage(DDSBlockFormat format, BOOL header_only, int width, int height) {
	switch (format) {
		case DDS_BLOCK_BC4:
			return FreeImage_AllocateHeader(header_only, width, height, 8);
		case DDS_BLOCK_BC5:
			return FreeImage_AllocateHeader(header_only, width, height, 24, FI_RGBA_RED_MASK, FI_RGBA_GREEN_MASK, FI_RGBA_BLUE_MASK);
		case DDS_BLOCK_BC6H_UF16:
		case DDS_BLOCK_BC6H_SF16:
			return FreeImage_AllocateHeaderT(header_only, FIT_RGBF, width, height);
		default:
			return FreeImage_AllocateHeader(header_only, width, height, 32, FI_RGBA_RED_MASK, FI_RGBA_GREEN_MASK, FI_RGBA_BLUE_MASK);
	}
}

/**
@param format Block format
@param desc DDS_HEADER structure
@param header_only TRUE to load no pixels
@param io FreeImage IO
@param handle FreeImage handle
@return Returns NULL if the file is truncated
*/
static FIBITMAP *
LoadBlocks(DDSBlockFormat format, const DDSURFACEDESC2 *desc, BOOL header_only, FreeImageIO *io, fi_handle handle) {
	// the size need not be a multiple of the block size: the last blocks are then cut
	const int width = (int)desc->dwWidth;
	const int height = (int)desc->dwHeight;

	FIBITMAP *dib = AllocateBlockImage(format, header_only, width, height);
	if (dib == NULL || header_only) {
		return dib;
	}

	const unsigned block_bytes = (format == DDS_BLOCK_BC1 || format == DDS_BLOCK_BC4) ? DDS_SMALL_BLOCK_BYTES : DDS_LARGE_BLOCK_BYTES;
	const unsigned blocks = ((unsigned)width + DDS_BLOCK_SIZE - 1) / DDS_BLOCK_SIZE;

	BYTE *input_buffer = (BYTE*)malloc((size_t)blocks * block_bytes);
	BOOL bSuccess = (input_buffer != NULL);

	// large enough for the RGB floats of BC6H, the largest pixels
	float pixels[DDS_BLOCK_SIZE * DDS_BLOCK_SIZE * 3];

	for (int y = 0; bSuccess && y < height; y += DDS_BLOCK_SIZE) {
		if (io->read_proc(input_buffer, block_bytes, blocks, handle) != blocks) {
			bSuccess = FALSE;
			break;
		}

		const int rows = MIN(DDS_BLOCK_SIZE, height - y);

		for (int x = 0; x < width; x += DDS_BLOCK_SIZE) {
			const int columns = MIN(DDS_BLOCK_SIZE, width - x);

			DecodeBlock(format, input_buffer + (size_t)(x / DDS_BLOCK_SIZE) * block_bytes, pixels);

			for (int row = 0; row < rows; row++) {
				CopyBlockRow(format, pixels, row, FreeImage_GetScanLine(dib, height - (y + row) - 1), x, columns);
			}
		}
	}
	free(input_buffer);

	if (!bSuccess) {
		FreeImage_Unload(dib);
		return NULL;
	}

	return dib;
}

/**
Load the image of a file with a DDS_HEADER_DXT10 header
@param desc DDS_HEADER structure
@param header_only TRUE to load no pixels
@param io FreeImage IO
@param handle FreeImage handle, after the DDS_HEADER
@return Returns NULL if the format is not supported or the file is truncated
*/
static FIBITMAP *
LoadDXT10(const DDSURFACEDESC2 *desc, BOOL header_only, FreeImageIO *io, fi_handle handle) {
	DDSHEADERDXT10 header;

	if (io->read_proc(&header, sizeof(header), 1, handle) != 1) {
		return NULL;
	}
#ifdef FREEIMAGE_BIGENDIAN
	SwapHeaderDXT10(&header);
#endif
	if (header.resourceDimension != DDS_DIMENSION_TEXTURE2D) {
		return NULL;
	}

	const DDSBlockFormat format = GetDXGIBlockFormat(header.dxgiFormat);
	if (format != DDS_BLOCK_UNKNOWN) {
		return LoadBlocks(format, desc, header_only, io, handle);
	}

	DDSURFACEDESC2 rgb_desc = *desc;
	if (GetDXGIPixelFormat(header.dxgiFormat, &rgb_desc.ddspf)) {
		return LoadRGB(&rgb_desc, header_only, io, handle);
	}

	return NULL;
}

// ==========================================================
// Plugin Implementation
// ==========================================================

static const char * DLL_CALLCONV
Format() {
	return "DDS";
}

static const char * DLL_CALLCONV
Description() {
	return "DirectX Surface";
}

static const char * DLL_CALLCONV
Extension() {
	return "dds";
}

static const char * DLL_CALLCONV
RegExpr() {
	return NULL;
}

static const char * DLL_CALLCONV
MimeType() {
	return "image/x-dds";
}

static BOOL DLL_CALLCONV
Validate(FreeImageIO *io, fi_handle handle) {
	DDSHEADER header;
	memset(&header, 0, sizeof(header));
	io->read_proc(&header, 1, sizeof(header), handle);
#ifdef FREEIMAGE_BIGENDIAN
	SwapHeader(&header);
#endif
	if (header.dwMagic != MAKEFOURCC('D', 'D', 'S', ' ')) {
		return FALSE;
	}
	if (header.surfaceDesc.dwSize != sizeof(header.surfaceDesc) || header.surfaceDesc.ddspf.dwSize != sizeof(header.surfaceDesc.ddspf)) {
		return FALSE;
	}
	return TRUE;
}

static BOOL DLL_CALLCONV
SupportsExportDepth(int depth) {
	return FALSE;
}

static BOOL DLL_CALLCONV 
SupportsExportType(FREE_IMAGE_TYPE type) {
	return FALSE;
}

static BOOL DLL_CALLCONV
SupportsNoPixels() {
	return TRUE;
}

// ----------------------------------------------------------

static void * DLL_CALLCONV
Open(FreeImageIO *io, fi_handle handle, BOOL read) {
	return NULL;
}

static void DLL_CALLCONV
Close(FreeImageIO *io, fi_handle handle, void *data) {
}

// ----------------------------------------------------------

static FIBITMAP * DLL_CALLCONV
Load(FreeImageIO *io, fi_handle handle, int page, int flags, void *data) {
	DDSHEADER header;

	const BOOL header_only = (flags & FIF_LOAD_NOPIXELS) == FIF_LOAD_NOPIXELS;

	memset(&header, 0, sizeof(header));
	if (io->read_proc(&header, sizeof(header), 1, handle) != 1) {
		return NULL;
	}
#ifdef FREEIMAGE_BIGENDIAN
	SwapHeader(&header);
#endif

	const DDSURFACEDESC2 *surfaceDesc = &(header.surfaceDesc);

	// values which indicate what type of data is in the surface, see DDPF_*
	const DWORD dwFlags = surfaceDesc->ddspf.dwFlags;

	// the size must be positive as an int
	if (surfaceDesc->dwWidth == 0 || surfaceDesc->dwHeight == 0 || surfaceDesc->dwWidth > 0x7FFFFFFF || surfaceDesc->dwHeight > 0x7FFFFFFF) {
		return NULL;
	}

	if ((dwFlags & DDPF_RGB) == DDPF_RGB) {
		// uncompressed data
		return LoadRGB(surfaceDesc, header_only, io, handle);
	}
	if ((dwFlags & DDPF_FOURCC) == DDPF_FOURCC) {
		if (surfaceDesc->ddspf.dwFourCC == FOURCC_DX10) {
			return LoadDXT10(surfaceDesc, header_only, io, handle);
		}

		const DDSBlockFormat format = GetFourCCBlockFormat(surfaceDesc->ddspf.dwFourCC);
		if (format != DDS_BLOCK_UNKNOWN) {
			return LoadBlocks(format, surfaceDesc, header_only, io, handle);
		}
	}

	return NULL;
}

/*
static BOOL DLL_CALLCONV
Save(FreeImageIO *io, FIBITMAP *dib, fi_handle handle, int page, int flags, void *data) {
	return FALSE;
}
*/

// ==========================================================
//   Init
// ==========================================================

void DLL_CALLCONV
InitDDS(Plugin *plugin, int format_id) {
	s_format_id = format_id;

	plugin->format_proc = Format;
	plugin->description_proc = Description;
	plugin->extension_proc = Extension;
	plugin->regexpr_proc = RegExpr;
	plugin->open_proc = Open;
	plugin->close_proc = Close;
	plugin->pagecount_proc = NULL;
	plugin->pagecapability_proc = NULL;
	plugin->load_proc = Load;
	plugin->save_proc = NULL;	//Save;	// not implemented (yet?)
	plugin->validate_proc = Validate;
	plugin->mime_proc = MimeType;
	plugin->supports_export_bpp_proc = SupportsExportDepth;
	plugin->supports_export_type_proc = SupportsExportType;
	plugin->supports_icc_profiles_proc = NULL;
	plugin->supports_no_pixels_proc = SupportsNoPixels;
}
