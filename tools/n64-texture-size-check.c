/* Test Glide64's actual download path, including its in-place conversion.
 * Give it unrelated screen and texture dimensions. Check every output
 * texel and require that the rest of the scratch buffer stays intact. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glide2gl/src/Glitch64/glitch64_textures.c"
#undef glTexImage2D

int width, height, bgra8888_support;
static unsigned count, uploads, queued, seen_w, seen_h, held;
static uint32_t input[640*480+16], actual[640*480+16], expected[640*480+16];

void bgl_ActiveTexture(GLenum unit) {}
void bgl_BindTexture(GLenum target, GLuint id) {}
void bgl_TexParameteri(GLenum target, GLenum key, GLint value) {}
void bgl_GenTextures(GLsizei n, GLuint *t) { *t = 1; }
void bgl_DeleteTextures(GLsizei n, const GLuint *t) {}
void bgl_sync(void) {}
bool bgl_hold_image(GLuint id, GLint internal, GLsizei w, GLsizei h,
                    GLenum fmt, GLenum type, const void *pixels)
{
   if (!held) return false;
   seen_w = w; seen_h = h; queued++;
   return true;
}
void glTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
                  GLint border, GLenum format, GLenum type, const void *pixels)
{
   seen_w = w; seen_h = h; uploads++;
}

static int one(unsigned fmt, unsigned lod, int aspect)
{
   GrTexInfo info = {0};
   unsigned w = 1u << lod, h = w, i;
   uint8_t *src = (uint8_t*)input, *dst = (uint8_t*)expected;
   if (aspect < 0) w >>= -aspect; else h >>= aspect;
   info.largeLodLog2 = info.smallLodLog2 = lod;
   info.aspectRatioLog2 = aspect;
   info.format = fmt; info.data = actual;
   memcpy(actual, input, sizeof input);
   memcpy(expected, input, sizeof input);
   for (i = 0; i < w*h; i++) {
      uint8_t a = src[i], lo = src[i*2], hi = src[i*2+1];
      uint16_t t = (uint16_t)(lo | hi << 8);
      switch (fmt) {
      case GR_TEXFMT_ALPHA_8: dst[2*i] = dst[2*i+1] = a; break;
      case GR_TEXFMT_ALPHA_INTENSITY_44:
         dst[2*i] = (a & 15) * 17; dst[2*i+1] = (a >> 4) * 17; break;
      case GR_TEXFMT_INTENSITY_8:
         dst[4*i] = dst[4*i+1] = dst[4*i+2] = a; dst[4*i+3] = 255; break;
      case GR_TEXFMT_ALPHA_INTENSITY_88:
         dst[4*i] = dst[4*i+1] = dst[4*i+2] = lo; dst[4*i+3] = hi; break;
      case GR_TEXFMT_RGB_565:
         dst[4*i] = hi & 248; dst[4*i+1] = (t >> 3) & 252;
         dst[4*i+2] = (lo & 31) * 8; dst[4*i+3] = 255; break;
      case GR_TEXFMT_ARGB_1555:
         dst[2*i] = (uint8_t)(lo * 2 + (hi >> 7));
         dst[2*i+1] = (uint8_t)(hi * 2 + (lo >> 7)); break;
      case GR_TEXFMT_ARGB_4444:
         dst[4*i] = (hi & 15) * 16; dst[4*i+1] = lo & 240;
         dst[4*i+2] = (lo & 15) * 16; dst[4*i+3] = hi & 240; break;
      case GR_TEXFMT_ARGB_8888:
         if (!bgra8888_support) { dst[4*i] = src[4*i+2]; dst[4*i+2] = src[4*i]; }
         break;
      default: abort();
      }
   }
   uploads = queued = 0;
   grTexSource(GR_TMU0, 0, GR_MIPMAPLEVELMASK_BOTH, &info, true);
   count++;
   if (seen_w != w || seen_h != h || uploads != 1-held || queued != held ||
       memcmp(actual, expected, sizeof expected)) {
      if (count < 8) printf("incorrect conversion: screen %dx%d texture %ux%u format %u\n", width,height,w,h,fmt);
      return 1;
   }
   grTexSource(GR_TMU1, 0, GR_MIPMAPLEVELMASK_BOTH, &info, false);
   return uploads != 1-held || queued != held || memcmp(actual, expected, sizeof expected);
}

int main(void)
{
   unsigned i, j, s, f, bad = 0;
   const unsigned formats[] = {GR_TEXFMT_ALPHA_INTENSITY_44,GR_TEXFMT_ALPHA_8,
      GR_TEXFMT_INTENSITY_8,GR_TEXFMT_ALPHA_INTENSITY_88,GR_TEXFMT_RGB_565,
      GR_TEXFMT_ARGB_1555,GR_TEXFMT_ARGB_4444,GR_TEXFMT_ARGB_8888};
   const int shapes[][2]={{5,0},{0,0},{3,-3},{3,3},{6,1},{6,-1},{8,0},{9,0},{9,-1},{9,1}};
   for (i=0;i<sizeof input/sizeof input[0];i++) input[i]=0x7248ac39u+i*0x9e3779b9u;
   init_textures();
   for (s=1;s<=2;s++) {
      width=320*s; height=240*s;
      for (held=0;held<2;held++)
         for (j=0;j<sizeof shapes/sizeof shapes[0];j++)
            for (f=0;f<sizeof formats/sizeof formats[0];f++)
               for (bgra8888_support=0;bgra8888_support<=(formats[f]==GR_TEXFMT_ARGB_8888);bgra8888_support++)
                  bad+=one(formats[f],shapes[j][0],shapes[j][1]);
   }
   free_textures();
   printf("Texture sizes: %u cases, %u incorrect\n",count,bad);
   return bad != 0 || count != 360;
}
