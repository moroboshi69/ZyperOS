/* SPDX-License-Identifier: GPL-3.0-only
 * A stand-in for a GLES 3.1 driver, and SDL's own save and load of a context's
 * objects (SDL_zyglstate.c, taken out of plastron's sdl2 patch) run over it:
 * tools/sdl-states-check.py writes GLES3/gl31.h from the lines that begin with
 * "GL " here and from the names the code uses, and builds this with it.
 * It gives names as Mesa does, the lowest free one first, and answers for an
 * object only once it was bound. */
#define ZYGL_STANDIN
#include <GLES3/gl31.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define GL __attribute__((visibility("default"), used))
#define NM 70000
#define NO_ 4096                        /* names with contents */
enum { BUF, TEX, FBO, RBO, SAM, VAO, PRG, KINDS };
enum { UNITS = 4, UTYPES = 24 };
static unsigned char given[KINDS][NM];  /* 1 given, 2 an object */
static struct tex { int target, w, h, fmt, levels, imm, comp, rs, type, par[16]; unsigned px[2][6]; } tex[NO_];
static struct buf { int size, usage, mapped; unsigned char d[64]; } buf[NO_];
static struct prg { int shader, linked, nobin, cube, gone; float u[UTYPES][16]; } prg[NO_];
static struct vao { int a[4][8]; const void *p[4]; float c[4][4]; int eb; } vao[NO_];
static int blit_l, blit_s, rbo_red[NO_], rbo_w[NO_], fbo_at[NO_][6][4], sam[NO_][16];
/* What a program sets and must find again */
static struct { int i[GL_LAST_][4]; float f[GL_LAST_][4]; unsigned char on[GL_LAST_], mask[4]; int unit, tex[UNITS][2], sam[UNITS], ubo[UNITS][3]; } g;
static int err, samples, indexed, full; static GLuint query;           /* full: the driver has no memory for this many textures */
static int kid(GLenum t) { return t == GL_TEXTURE_CUBE_MAP; }
static void gen(int k, int n, GLuint *o) { int i, m = 1; for (i = 0; i < n; i++) { while (given[k][m]) m++; given[k][m] = 1; o[i] = m; } }
/* GL's own rule: what is deleted is bound nowhere any more, but only the bound
 * framebuffers and the bound vertex array let go of it; others keep the name */
static void detach(int k, GLuint m) { int i, j, *p;
	for (i = 0; i < UNITS; i++) { for (j = 0; j < 2; j++) if (k == TEX && g.tex[i][j] == (int)m) g.tex[i][j] = 0;
		if (k == SAM && g.sam[i] == (int)m) g.sam[i] = 0;
		if (k == BUF && g.ubo[i][0] == (int)m) g.ubo[i][0] = 0; }
	if (k == RBO && g.i[GL_RENDERBUFFER_BINDING][0] == (int)m) g.i[GL_RENDERBUFFER_BINDING][0] = 0;
	if (k == BUF) { const int b[] = { GL_ARRAY_BUFFER_BINDING, GL_COPY_READ_BUFFER_BINDING, GL_COPY_WRITE_BUFFER_BINDING, GL_PIXEL_PACK_BUFFER_BINDING, GL_PIXEL_UNPACK_BUFFER_BINDING, GL_UNIFORM_BUFFER_BINDING }; for (i = 0; i < 6; i++) if (g.i[b[i]][0] == (int)m) g.i[b[i]][0] = 0; }
 if (k == TEX || k == RBO) for (j = 0; j < 2; j++) for (i = 0; i < 6; i++) { p = fbo_at[g.i[j ? GL_READ_FRAMEBUFFER_BINDING : GL_DRAW_FRAMEBUFFER_BINDING][0]][i]; if (p[0] == (k == TEX ? GL_TEXTURE : GL_RENDERBUFFER) && p[1] == (int)m) memset(p, 0, 16); }
	if (k == BUF) { struct vao *v = &vao[g.i[GL_VERTEX_ARRAY_BINDING][0]]; for (i = 0; i < 4; i++) if (v->a[i][7] == (int)m) v->a[i][7] = 0; if (v->eb == (int)m) v->eb = 0; } }
static void del(int k, int n, const GLuint *o)
{
	while (n--) { GLuint m = o[n]; given[k][m] = 0; if (m >= NO_) continue;
		detach(k, m);
		if (k == TEX) memset(&tex[m], 0, sizeof *tex); else if (k == PRG) memset(&prg[m], 0, sizeof *prg); else if (k == BUF) memset(&buf[m], 0, sizeof *buf); else if (k == VAO) memset(&vao[m], 0, sizeof *vao); }
}
#define NAMES_OF(K, s) \
	GL void glGen##s(GLsizei n, GLuint *o) { gen(K, n, o); } \
	GL void glDelete##s(GLsizei n, const GLuint *o) { del(K, n, o); }
/* GLNAMES Buffers Textures Framebuffers Renderbuffers Samplers VertexArrays */
NAMES_OF(BUF, Buffers) NAMES_OF(TEX, Textures) NAMES_OF(FBO, Framebuffers) NAMES_OF(RBO, Renderbuffers) NAMES_OF(SAM, Samplers) NAMES_OF(VAO, VertexArrays)
static GLboolean is(int k, GLuint n) { return n && n < NM && given[k][n] == 2; }
GL GLboolean glIsBuffer(GLuint n) { return is(BUF, n); }
GL GLboolean glIsTexture(GLuint n) { return is(TEX, n); }
GL GLboolean glIsFramebuffer(GLuint n) { return is(FBO, n); }
GL GLboolean glIsRenderbuffer(GLuint n) { return is(RBO, n); }
GL GLboolean glIsSampler(GLuint n) { return n && n < NM && given[SAM][n]; }
GL GLboolean glIsVertexArray(GLuint n) { return is(VAO, n); }
GL GLboolean glIsShader(GLuint n) { return is(PRG, n) && prg[n].shader; }
GL GLboolean glIsProgram(GLuint n) { return is(PRG, n) && !prg[n].shader; }
GL GLenum glGetError(void) { int e = err; err = 0; return e; }
GL void glFinish(void) { }
GL const GLubyte *glGetString(GLenum e) { (void)e; return (const GLubyte *)"OpenGL ES 3.2"; }
/* state */
GL void glEnable(GLenum e) { g.on[e] = 1; }
GL void glDisable(GLenum e) { g.on[e] = 0; }
GL GLboolean glIsEnabled(GLenum e) { return g.on[e]; }
GL void glPixelStorei(GLenum e, GLint v) { g.i[e][0] = v; }
static int bound(GLenum t) { return t == GL_ARRAY_BUFFER ? GL_ARRAY_BUFFER_BINDING : t == GL_COPY_READ_BUFFER ? GL_COPY_READ_BUFFER_BINDING : t == GL_COPY_WRITE_BUFFER ? GL_COPY_WRITE_BUFFER_BINDING :
	t == GL_PIXEL_PACK_BUFFER ? GL_PIXEL_PACK_BUFFER_BINDING : t == GL_PIXEL_UNPACK_BUFFER ? GL_PIXEL_UNPACK_BUFFER_BINDING : t == GL_UNIFORM_BUFFER ? GL_UNIFORM_BUFFER_BINDING : GL_TRANSFORM_FEEDBACK_BUFFER_BINDING; }
GL void glBindBuffer(GLenum t, GLuint n) { if (n) given[BUF][n] = 2; if (t == GL_ELEMENT_ARRAY_BUFFER) vao[g.i[GL_VERTEX_ARRAY_BINDING][0]].eb = n; else g.i[bound(t)][0] = n; }
GL void glBindBufferRange(GLenum t, GLuint i, GLuint n, GLintptr o, GLsizeiptr z) { glBindBuffer(t, n); g.ubo[i][0] = n; g.ubo[i][1] = (int)o; g.ubo[i][2] = (int)z; }
GL void glBindBufferBase(GLenum t, GLuint i, GLuint n) { glBindBufferRange(t, i, n, 0, 0); }
GL void glActiveTexture(GLenum e) { g.unit = e - GL_TEXTURE0; }
GL void glBindSampler(GLuint u, GLuint n) { g.sam[u] = n; }
GL void glBindTexture(GLenum t, GLuint n) {
	if (n && given[TEX][n] == 2 && tex[n].target != (int)t) { err = GL_INVALID_OPERATION; return; }
	if (n && given[TEX][n] != 2) { given[TEX][n] = 2; memset(&tex[n], 0, sizeof tex[n]); tex[n].target = t; }
	if (t != GL_TEXTURE_2D && t != GL_TEXTURE_CUBE_MAP) return;
	g.tex[g.unit][kid(t)] = n; }
GL void glBindVertexArray(GLuint n) { if (n) given[VAO][n] = 2; g.i[GL_VERTEX_ARRAY_BINDING][0] = n; }
GL void glBindRenderbuffer(GLenum t, GLuint n) { (void)t; if (n) given[RBO][n] = 2; g.i[GL_RENDERBUFFER_BINDING][0] = n; }
GL void glBindFramebuffer(GLenum t, GLuint n) { if (n) given[FBO][n] = 2; if (t != GL_READ_FRAMEBUFFER) g.i[GL_DRAW_FRAMEBUFFER_BINDING][0] = n; if (t != GL_DRAW_FRAMEBUFFER) g.i[GL_READ_FRAMEBUFFER_BINDING][0] = n; }
#define GI(e, ...) do { int v_[] = { __VA_ARGS__ }; memcpy(g.i[e], v_, sizeof v_); } while (0)
#define GF(e, ...) do { float v_[] = { __VA_ARGS__ }; memcpy(g.f[e], v_, sizeof v_); } while (0)
GL void glViewport(GLint a, GLint b, GLsizei c, GLsizei d) { GI(GL_VIEWPORT, a, b, c, d); }
GL void glScissor(GLint a, GLint b, GLsizei c, GLsizei d) { GI(GL_SCISSOR_BOX, a, b, c, d); }
GL void glClearColor(GLfloat a, GLfloat b, GLfloat c, GLfloat d) { GF(GL_COLOR_CLEAR_VALUE, a, b, c, d); }
GL void glClearDepthf(GLfloat a) { GF(GL_DEPTH_CLEAR_VALUE, a); }
GL void glClearStencil(GLint a) { GI(GL_STENCIL_CLEAR_VALUE, a); }
GL void glBlendColor(GLfloat a, GLfloat b, GLfloat c, GLfloat d) { GF(GL_BLEND_COLOR, a, b, c, d); }
GL void glDepthRangef(GLfloat a, GLfloat b) { GF(GL_DEPTH_RANGE, a, b); }
GL void glLineWidth(GLfloat a) { GF(GL_LINE_WIDTH, a); }
GL void glDepthFunc(GLenum a) { GI(GL_DEPTH_FUNC, a); }
GL void glDepthMask(GLboolean a) { GI(GL_DEPTH_WRITEMASK, a); }
GL void glCullFace(GLenum a) { GI(GL_CULL_FACE_MODE, a); }
GL void glFrontFace(GLenum a) { GI(GL_FRONT_FACE, a); }
GL void glBlendFuncSeparate(GLenum a, GLenum b, GLenum c, GLenum d) { GI(GL_BLEND_SRC_RGB, a); GI(GL_BLEND_DST_RGB, b); GI(GL_BLEND_SRC_ALPHA, c); GI(GL_BLEND_DST_ALPHA, d); }
GL void glBlendEquationSeparate(GLenum a, GLenum b) { GI(GL_BLEND_EQUATION_RGB, a); GI(GL_BLEND_EQUATION_ALPHA, b); }
GL void glStencilFuncSeparate(GLenum f, GLenum a, GLint b, GLuint c) { if (f == GL_FRONT) { GI(GL_STENCIL_FUNC, a); GI(GL_STENCIL_REF, b); GI(GL_STENCIL_VALUE_MASK, c); } else { GI(GL_STENCIL_BACK_FUNC, a); GI(GL_STENCIL_BACK_REF, b); GI(GL_STENCIL_BACK_VALUE_MASK, c); } }
GL void glStencilOpSeparate(GLenum f, GLenum a, GLenum b, GLenum c) { if (f == GL_FRONT) { GI(GL_STENCIL_FAIL, a); GI(GL_STENCIL_PASS_DEPTH_FAIL, b); GI(GL_STENCIL_PASS_DEPTH_PASS, c); } else { GI(GL_STENCIL_BACK_FAIL, a); GI(GL_STENCIL_BACK_PASS_DEPTH_FAIL, b); GI(GL_STENCIL_BACK_PASS_DEPTH_PASS, c); } }
GL void glStencilMaskSeparate(GLenum f, GLuint a) { if (f == GL_FRONT) GI(GL_STENCIL_WRITEMASK, a); else GI(GL_STENCIL_BACK_WRITEMASK, a); }
GL void glColorMask(GLboolean a, GLboolean b, GLboolean c, GLboolean d) { g.mask[0] = a; g.mask[1] = b; g.mask[2] = c; g.mask[3] = d; }
GL void glPolygonOffset(GLfloat a, GLfloat b) { GF(GL_POLYGON_OFFSET_FACTOR, a); GF(GL_POLYGON_OFFSET_UNITS, b); }
GL void glDrawBuffers(GLsizei n, const GLenum *b) { (void)n; (void)b; }
GL void glReadBuffer(GLenum b) { (void)b; }
GL void glGetIntegerv(GLenum e, GLint *v) {
	if (e == GL_MAJOR_VERSION) *v = 3; else if (e == GL_MINOR_VERSION) *v = 2; else if (e == GL_NUM_PROGRAM_BINARY_FORMATS) *v = 1; else if (e == GL_MAX_COLOR_ATTACHMENTS) *v = 4;
	else if (e == GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS || e == GL_MAX_UNIFORM_BUFFER_BINDINGS || e == GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS) *v = UNITS; else if (e == GL_MAX_VERTEX_ATTRIBS) *v = 4;
	else if (e == GL_ACTIVE_TEXTURE) *v = GL_TEXTURE0 + g.unit; else if (e == GL_TEXTURE_BINDING_2D) *v = g.tex[g.unit][0]; else if (e == GL_TEXTURE_BINDING_CUBE_MAP) *v = g.tex[g.unit][1];
	else if (e == GL_SAMPLER_BINDING) *v = g.sam[g.unit]; else if (e == GL_ELEMENT_ARRAY_BUFFER_BINDING) *v = vao[g.i[GL_VERTEX_ARRAY_BINDING][0]].eb;
	else if (e == GL_VIEWPORT || e == GL_SCISSOR_BOX) memcpy(v, g.i[e], 16); else *v = g.i[e][0]; }
GL void glGetIntegeri_v(GLenum e, GLuint i, GLint *v) { *v = e == GL_UNIFORM_BUFFER_BINDING ? g.ubo[i][0] : e == GL_SHADER_STORAGE_BUFFER_BINDING && i == 3 ? indexed : 0; }
GL GLboolean glIsQuery(GLuint n) { return n && n == query; }
GL GLboolean glIsTransformFeedback(GLuint n) { (void)n; return 0; }
GL GLboolean glIsProgramPipeline(GLuint n) { (void)n; return 0; }
GL void glGetInteger64i_v(GLenum e, GLuint i, GLint64 *v) { *v = g.ubo[i][e == GL_UNIFORM_BUFFER_START ? 1 : 2]; }
GL void glGetFloatv(GLenum e, GLfloat *v) { int n = e == GL_COLOR_CLEAR_VALUE || e == GL_BLEND_COLOR ? 4 : e == GL_DEPTH_RANGE ? 2 : 1; memcpy(v, g.f[e], 4 * n); }
GL void glGetBooleanv(GLenum e, GLboolean *v) { (void)e; memcpy(v, g.mask, 4); }
/* programs: each linked one has a uniform of every type but the samplers */
static const struct { GLenum t; int n; char k; } ut[] = { { GL_FLOAT, 1, 'f' }, { GL_FLOAT_VEC2, 2, 'f' }, { GL_FLOAT_VEC3, 3, 'f' }, { GL_FLOAT_VEC4, 4, 'f' }, { GL_INT, 1, 'i' }, { GL_INT_VEC2, 2, 'i' }, { GL_INT_VEC3, 3, 'i' }, { GL_INT_VEC4, 4, 'i' },
	{ GL_UNSIGNED_INT, 1, 'u' }, { GL_UNSIGNED_INT_VEC2, 2, 'u' }, { GL_UNSIGNED_INT_VEC3, 3, 'u' }, { GL_UNSIGNED_INT_VEC4, 4, 'u' }, { GL_BOOL_VEC2, 2, 'i' },
	{ GL_FLOAT_MAT2, 0x22, 'm' }, { GL_FLOAT_MAT3, 0x33, 'm' }, { GL_FLOAT_MAT4, 0x44, 'm' }, { GL_FLOAT_MAT2x3, 0x23, 'm' }, { GL_FLOAT_MAT2x4, 0x24, 'm' }, { GL_FLOAT_MAT3x2, 0x32, 'm' }, { GL_FLOAT_MAT3x4, 0x34, 'm' },
	{ GL_FLOAT_MAT4x2, 0x42, 'm' }, { GL_FLOAT_MAT4x3, 0x43, 'm' } };
enum { NU = sizeof ut / sizeof *ut };
static int un(int i) { return ut[i].k == 'm' ? (ut[i].n >> 4) * (ut[i].n & 15) : ut[i].n; }
static void put(int loc, int n, char k, const void *v) { int p = g.i[GL_CURRENT_PROGRAM][0]; if (loc < 0 || loc >= NU) return; if (ut[loc].k != k || ut[loc].n != n) { err = GL_INVALID_OPERATION; return; } memcpy(prg[p].u[loc], v, 4 * un(loc)); }
static GLuint made(int shader) { GLuint n; gen(PRG, 1, &n); given[PRG][n] = 2; if (n < NO_) { prg[n].shader = shader; } return n; }
GL GLuint glCreateProgram(void) { return made(0); }
GL GLuint glCreateShader(GLenum t) { return made(t); }
/* GL's own rule: one that is deleted while it is in use goes when another is used */
GL void glDeleteProgram(GLuint n) { if (n && n == (GLuint)g.i[GL_CURRENT_PROGRAM][0]) prg[n].gone = 1; else if (n) del(PRG, 1, &n); }
GL void glUseProgram(GLuint n) { GLuint o = g.i[GL_CURRENT_PROGRAM][0]; if (n && !is(PRG, n)) { err = GL_INVALID_VALUE; return; } g.i[GL_CURRENT_PROGRAM][0] = n; if (o && o != n && prg[o].gone) del(PRG, 1, &o); }
GL void glDeleteShader(GLuint n) { del(PRG, 1, &n); }
GL void glShaderSource(GLuint n, GLsizei c, const GLchar *const *s, const GLint *l) { (void)c; (void)l; prg[n].cube = strstr(*s, "samplerCube") != NULL; }
GL void glCompileShader(GLuint n) { (void)n; }
GL void glAttachShader(GLuint p, GLuint s) { prg[p].cube |= prg[s].cube; }
GL void glLinkProgram(GLuint p) { prg[p].linked = 1; }
GL void glGetShaderiv(GLuint n, GLenum e, GLint *v) { *v = e == GL_SHADER_TYPE ? prg[n].shader : 0; }
GL void glGetShaderSource(GLuint n, GLsizei m, GLsizei *l, GLchar *s) { (void)n; (void)m; (void)l; (void)s; }
GL void glGetProgramiv(GLuint n, GLenum e, GLint *v) { struct prg *p = &prg[n]; *v = e == GL_LINK_STATUS ? p->linked : e == GL_DELETE_STATUS ? p->gone : e == GL_PROGRAM_BINARY_LENGTH ? p->linked && !p->nobin ? 4 : 0 : e == GL_ACTIVE_UNIFORMS ? NU : 0; }
GL void glGetAttachedShaders(GLuint n, GLsizei m, GLsizei *c, GLuint *s) { (void)n; (void)m; (void)s; *c = 0; }
GL void glGetProgramBinary(GLuint n, GLsizei m, GLsizei *l, GLenum *f, void *b) { (void)m; *l = prg[n].nobin ? 0 : 4; *f = 1; if (*l) memcpy(b, "BIN", 4); }
GL void glProgramBinary(GLuint n, GLenum f, const void *b, GLsizei l) { (void)f; prg[n].linked = l == 4 && !memcmp(b, "BIN", 4); }
GL void glGetActiveUniform(GLuint p, GLuint i, GLsizei m, GLsizei *l, GLint *z, GLenum *t, GLchar *s) { (void)p; (void)l; snprintf(s, m, "u%u", i); *z = 1; *t = ut[i].t; }
GL GLint glGetUniformLocation(GLuint p, const GLchar *s) { (void)p; return *s == 'u' ? atoi(s + 1) : *s == 'l' ? 100 : *s == 's' ? 101 : -1; }
GL void glGetUniformfv(GLuint p, GLint l, GLfloat *v) { memcpy(v, prg[p].u[l], 4 * un(l)); }
GL void glGetUniformiv(GLuint p, GLint l, GLint *v) { memcpy(v, prg[p].u[l], 4 * un(l)); }
GL void glGetUniformuiv(GLuint p, GLint l, GLuint *v) { memcpy(v, prg[p].u[l], 4 * un(l)); }
GL void glGetActiveUniformBlockiv(GLuint p, GLuint i, GLenum e, GLint *v) { (void)p; (void)i; (void)e; *v = 0; }
GL void glUniformBlockBinding(GLuint p, GLuint i, GLuint b) { (void)p; (void)i; (void)b; }
GL void glUniform1f(GLint l, GLfloat v) { (void)l; (void)v; }
GL void glUniform1i(GLint l, GLint v) { if (l == 100) blit_l = v; if (l == 101) blit_s = v; }
GL void glUniform1fv(GLint l, GLsizei c, const GLfloat *v) { (void)c; put(l, 1, 'f', v); }
GL void glUniform2fv(GLint l, GLsizei c, const GLfloat *v) { (void)c; put(l, 2, 'f', v); }
GL void glUniform3fv(GLint l, GLsizei c, const GLfloat *v) { (void)c; put(l, 3, 'f', v); }
GL void glUniform4fv(GLint l, GLsizei c, const GLfloat *v) { (void)c; put(l, 4, 'f', v); }
GL void glUniform1iv(GLint l, GLsizei c, const GLint *v) { (void)c; put(l, 1, 'i', v); }
GL void glUniform2iv(GLint l, GLsizei c, const GLint *v) { (void)c; put(l, 2, 'i', v); }
GL void glUniform3iv(GLint l, GLsizei c, const GLint *v) { (void)c; put(l, 3, 'i', v); }
GL void glUniform4iv(GLint l, GLsizei c, const GLint *v) { (void)c; put(l, 4, 'i', v); }
GL void glUniform1uiv(GLint l, GLsizei c, const GLuint *v) { (void)c; put(l, 1, 'u', v); }
GL void glUniform2uiv(GLint l, GLsizei c, const GLuint *v) { (void)c; put(l, 2, 'u', v); }
GL void glUniform3uiv(GLint l, GLsizei c, const GLuint *v) { (void)c; put(l, 3, 'u', v); }
GL void glUniform4uiv(GLint l, GLsizei c, const GLuint *v) { (void)c; put(l, 4, 'u', v); }
GL void glUniformMatrix2fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x22, 'm', v); }
GL void glUniformMatrix3fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x33, 'm', v); }
GL void glUniformMatrix4fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x44, 'm', v); }
GL void glUniformMatrix2x3fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x23, 'm', v); }
GL void glUniformMatrix2x4fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x24, 'm', v); }
GL void glUniformMatrix3x2fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x32, 'm', v); }
GL void glUniformMatrix3x4fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x34, 'm', v); }
GL void glUniformMatrix4x2fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x42, 'm', v); }
GL void glUniformMatrix4x3fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) { (void)c; (void)t; put(l, 0x43, 'm', v); }
/* buffers */
GL void glBufferData(GLenum t, GLsizeiptr z, const void *d, GLenum u) { struct buf *b = &buf[g.i[bound(t)][0]]; b->size = (int)z; b->usage = u; memcpy(b->d, d, z); }
GL void glGetBufferParameteriv(GLenum t, GLenum e, GLint *v) { struct buf *b = &buf[g.i[bound(t)][0]]; *v = e == GL_BUFFER_SIZE ? b->size : e == GL_BUFFER_USAGE ? b->usage : b->mapped; }
GL void *glMapBufferRange(GLenum t, GLintptr o, GLsizeiptr z, GLbitfield a) { (void)z; (void)a; return buf[g.i[bound(t)][0]].d + o; }
GL GLboolean glUnmapBuffer(GLenum t) { (void)t; return 1; }
/* textures: one colour a level and face, two levels at most. What Mesa takes
 * from a GLES 3.1 program, {internal, format, type}: the answers of its own
 * _mesa_gles_error_check_format_and_type (main/glformats.c, 26.2.6), asked for
 * each format here. One that is not in it, as RGB10_A2 or the signed ones,
 * takes none of these */
static const GLenum takes[][3] = {
	{ GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE },
	{ GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4 },
	{ GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1 },
	{ GL_RGBA, GL_RGBA, GL_FLOAT },
	{ GL_RGBA, GL_BGRA_EXT, GL_UNSIGNED_BYTE },
	{ GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE },
	{ GL_RGBA8, GL_BGRA_EXT, GL_UNSIGNED_BYTE },
	{ GL_RGBA4, GL_RGBA, GL_UNSIGNED_BYTE },
	{ GL_RGBA4, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4 },
	{ GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_BYTE },
	{ GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1 },
	{ GL_RGB, GL_RGB, GL_UNSIGNED_BYTE },
	{ GL_RGB, GL_RGB, GL_UNSIGNED_SHORT_5_6_5 },
	{ GL_RGB, GL_RGB, GL_FLOAT },
	{ GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE },
	{ GL_RGB565, GL_RGB, GL_UNSIGNED_BYTE },
	{ GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5 },
	{ GL_BGRA_EXT, GL_RGBA, GL_UNSIGNED_BYTE },
	{ GL_BGRA_EXT, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4 },
	{ GL_BGRA_EXT, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1 },
	{ GL_BGRA_EXT, GL_RGBA, GL_FLOAT },
	{ GL_BGRA_EXT, GL_RGB, GL_UNSIGNED_BYTE },
	{ GL_BGRA_EXT, GL_RGB, GL_UNSIGNED_SHORT_5_6_5 },
	{ GL_BGRA_EXT, GL_RGB, GL_FLOAT },
	{ GL_BGRA_EXT, GL_BGRA_EXT, GL_UNSIGNED_BYTE },
	{ GL_BGRA_EXT, GL_RED, GL_UNSIGNED_BYTE },
	{ GL_BGRA_EXT, GL_RED, GL_FLOAT },
	{ GL_BGRA_EXT, GL_RG, GL_UNSIGNED_BYTE },
	{ GL_BGRA_EXT, GL_RG, GL_FLOAT },
	{ GL_BGRA_EXT, GL_ALPHA, GL_UNSIGNED_BYTE },
	{ GL_BGRA_EXT, GL_ALPHA, GL_FLOAT },
	{ GL_BGRA_EXT, GL_LUMINANCE, GL_UNSIGNED_BYTE },
	{ GL_BGRA_EXT, GL_LUMINANCE, GL_FLOAT },
	{ GL_BGRA_EXT, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE },
	{ GL_BGRA_EXT, GL_LUMINANCE_ALPHA, GL_FLOAT },
	{ GL_BGRA_EXT, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT },
	{ GL_BGRA_EXT, GL_DEPTH_COMPONENT, GL_FLOAT },
	{ GL_BGRA_EXT, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8 },
	{ GL_BGRA_EXT, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV },
	{ GL_BGRA8_EXT, GL_BGRA_EXT, GL_UNSIGNED_BYTE },
	{ GL_RED, GL_RED, GL_UNSIGNED_BYTE },
	{ GL_RED, GL_RED, GL_FLOAT },
	{ GL_R8, GL_RED, GL_UNSIGNED_BYTE },
	{ GL_RG, GL_RG, GL_UNSIGNED_BYTE },
	{ GL_RG, GL_RG, GL_FLOAT },
	{ GL_RG8, GL_RG, GL_UNSIGNED_BYTE },
	{ GL_ALPHA, GL_ALPHA, GL_UNSIGNED_BYTE },
	{ GL_ALPHA, GL_ALPHA, GL_FLOAT },
	{ GL_ALPHA8_EXT, GL_ALPHA, GL_UNSIGNED_BYTE },
	{ GL_LUMINANCE, GL_LUMINANCE, GL_UNSIGNED_BYTE },
	{ GL_LUMINANCE, GL_LUMINANCE, GL_FLOAT },
	{ GL_LUMINANCE8_EXT, GL_LUMINANCE, GL_UNSIGNED_BYTE },
	{ GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE },
	{ GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_FLOAT },
	{ GL_LUMINANCE8_ALPHA8_EXT, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE },
	{ GL_RGBA16F, GL_RGBA, GL_FLOAT },
	{ GL_SRGB8, GL_RGB, GL_UNSIGNED_BYTE },
	{ GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE },
	{ GL_SRGB8_ALPHA8, GL_BGRA_EXT, GL_UNSIGNED_BYTE },
	{ GL_DEPTH_COMPONENT, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT },
	{ GL_DEPTH_COMPONENT, GL_DEPTH_COMPONENT, GL_FLOAT },
	{ GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT },
	{ GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT },
	{ GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT },
	{ GL_DEPTH_STENCIL, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8 },
	{ GL_DEPTH_STENCIL, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV },
	{ GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8 },
	{ GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV },
};
static struct tex *at(GLenum t) { return &tex[g.tex[g.unit][t != GL_TEXTURE_2D]]; }
static int face(GLenum t) { return t == GL_TEXTURE_2D || t == GL_TEXTURE_CUBE_MAP ? 0 : (int)t - GL_TEXTURE_CUBE_MAP_POSITIVE_X; }
static int ti(GLenum e) { static const GLenum p[] = { GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R, GL_TEXTURE_BASE_LEVEL, GL_TEXTURE_MAX_LEVEL, GL_TEXTURE_COMPARE_MODE, GL_TEXTURE_COMPARE_FUNC,
	GL_TEXTURE_SWIZZLE_R, GL_TEXTURE_SWIZZLE_G, GL_TEXTURE_SWIZZLE_B, GL_TEXTURE_SWIZZLE_A }; int i; for (i = 0; i < 13; i++) if (p[i] == e) return i; return -1; }
static int depth(int f) { return f == GL_DEPTH_COMPONENT || f == GL_DEPTH_COMPONENT16 || f == GL_DEPTH_COMPONENT24 || f == GL_DEPTH_COMPONENT32F || f == GL_DEPTH_STENCIL || f == GL_DEPTH24_STENCIL8 || f == GL_DEPTH32F_STENCIL8; }
static int grey(int f) { return f == GL_ALPHA || f == GL_ALPHA8_EXT || f == GL_LUMINANCE || f == GL_LUMINANCE8_EXT || f == GL_LUMINANCE_ALPHA || f == GL_LUMINANCE8_ALPHA8_EXT; }
GL void glTexParameteri(GLenum t, GLenum e, GLint v) { if (ti(e) >= 0) at(t)->par[ti(e)] = v; }
GL void glGetTexParameteriv(GLenum t, GLenum e, GLint *v) { *v = ti(e) >= 0 ? at(t)->par[ti(e)] : e == GL_TEXTURE_IMMUTABLE_FORMAT ? at(t)->imm : at(t)->levels; }
GL void glGetTexLevelParameteriv(GLenum t, GLint l, GLenum e, GLint *v) { struct tex *x = at(t); int f = x->fmt; if (l >= x->levels) { *v = 0; return; }
	*v = e == GL_TEXTURE_WIDTH ? (x->w >> l ? x->w >> l : 1) : e == GL_TEXTURE_HEIGHT ? (x->h >> l ? x->h >> l : 1) : e == GL_TEXTURE_INTERNAL_FORMAT ? f : e == GL_TEXTURE_COMPRESSED ? x->comp :
		e == GL_TEXTURE_RED_SIZE ? x->rs : e == GL_TEXTURE_DEPTH_SIZE ? (depth(f) ? 24 : 0) : e == GL_TEXTURE_RED_TYPE ? (grey(f) || depth(f) ? GL_NONE : x->type) :
		e == GL_TEXTURE_ALPHA_TYPE ? (f == GL_RGBA || f == GL_RGBA8 || (grey(f) && f != GL_LUMINANCE && f != GL_LUMINANCE8_EXT) ? x->type : GL_NONE) : 0; }
/* One texel as the texture holds it, in RGBA bytes */
static unsigned texel(int fmt, GLenum ef, GLenum ty, const void *px)
{
	const unsigned char *b = px; unsigned h = 0, c[4] = { 0, 0, 0, 255 };
	if (ty != GL_UNSIGNED_BYTE) memcpy(&h, px, 2);
	if (ty == GL_UNSIGNED_SHORT_5_6_5) c[0] = (h >> 11) * 255 / 31, c[1] = (h >> 5 & 63) * 255 / 63, c[2] = (h & 31) * 255 / 31;
	else if (ty == GL_UNSIGNED_SHORT_4_4_4_4) c[0] = (h >> 12) * 17, c[1] = (h >> 8 & 15) * 17, c[2] = (h >> 4 & 15) * 17, c[3] = (h & 15) * 17;
	else if (ty == GL_UNSIGNED_SHORT_5_5_5_1) c[0] = (h >> 11) * 255 / 31, c[1] = (h >> 6 & 31) * 255 / 31, c[2] = (h >> 1 & 31) * 255 / 31, c[3] = (h & 1) * 255;
	else if (ef == GL_BGRA_EXT) c[0] = b[2], c[1] = b[1], c[2] = b[0], c[3] = b[3];
	else if (ef == GL_ALPHA) c[3] = b[0]; else if (ef == GL_LUMINANCE) c[0] = c[1] = c[2] = b[0]; else if (ef == GL_LUMINANCE_ALPHA) c[0] = c[1] = c[2] = b[0], c[3] = b[1];
	else { c[0] = b[0]; if (ef != GL_RED) c[1] = b[1]; if (ef == GL_RGB || ef == GL_RGBA) c[2] = b[2]; if (ef == GL_RGBA) c[3] = b[3]; }
	(void)fmt; return c[0] | c[1] << 8 | c[2] << 16 | c[3] << 24;
}
static int good(int in, GLenum ef, GLenum ty) { size_t i; for (i = 0; i < sizeof takes / sizeof *takes; i++) if (takes[i][0] == (GLenum)in && takes[i][1] == ef && takes[i][2] == ty) return 1; return 0; }
GL void glTexImage2D(GLenum t, GLint l, GLint f, GLsizei w, GLsizei h, GLint b, GLenum ef, GLenum ty, const void *px) { struct tex *x = at(t); (void)b;
	if (full && --full == 0) { err = GL_OUT_OF_MEMORY; return; }
	if (x->imm || !good(f, ef, ty)) { err = GL_INVALID_OPERATION; return; }
	if (!l) { x->w = w; x->h = h; x->fmt = f; x->comp = 0; x->type = GL_UNSIGNED_NORMALIZED; x->rs = grey(f) || depth(f) ? 0 : ty == GL_UNSIGNED_SHORT_4_4_4_4 || f == GL_RGBA4 ? 4 : ty == GL_UNSIGNED_SHORT_5_5_5_1 || ty == GL_UNSIGNED_SHORT_5_6_5 || f == GL_RGB5_A1 || f == GL_RGB565 ? 5 : 8; }
	if (l >= x->levels) x->levels = l + 1;
	if (px) x->px[l][face(t)] = texel(f, ef, ty, px); }
GL void glTexSubImage2D(GLenum t, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, const void *px) { struct tex *o = at(t); (void)x; (void)y; (void)w; (void)h;
	if (l >= o->levels || !good(o->fmt, f, ty)) { err = GL_INVALID_OPERATION; return; } o->px[l][face(t)] = texel(o->fmt, f, ty, px); }
GL void glTexStorage2D(GLenum t, GLsizei l, GLenum f, GLsizei w, GLsizei h) { struct tex *x = at(t); x->imm = 1; x->levels = l; x->w = w; x->h = h; x->fmt = f; x->type = GL_UNSIGNED_NORMALIZED;
	x->rs = grey(f) || depth(f) ? 0 : f == GL_RGBA4 ? 4 : f == GL_RGB5_A1 || f == GL_RGB565 ? 5 : f == GL_RGB10_A2 ? 10 : 8; }
#define AT fbo_at[g.i[GL_DRAW_FRAMEBUFFER_BINDING][0]]
GL void glFramebufferTexture2D(GLenum t, GLenum a, GLenum tt, GLuint n, GLint l) { int *p = AT[a - GL_COLOR_ATTACHMENT0]; (void)t; if (n && (!is(TEX, n) || (tex[n].target == GL_TEXTURE_2D) != (tt == GL_TEXTURE_2D))) { err = GL_INVALID_OPERATION; return; } p[0] = GL_TEXTURE; p[1] = n; p[2] = l; p[3] = tt == GL_TEXTURE_2D ? 0 : (int)tt; }
GL void glFramebufferRenderbuffer(GLenum t, GLenum a, GLenum r, GLuint n) { int *p = AT[a - GL_COLOR_ATTACHMENT0]; (void)t; (void)r; if (n && !is(RBO, n)) { err = GL_INVALID_OPERATION; return; } p[0] = GL_RENDERBUFFER; p[1] = n; }
GL void glGetFramebufferAttachmentParameteriv(GLenum t, GLenum a, GLenum e, GLint *v) { int *p = AT[a - GL_COLOR_ATTACHMENT0]; (void)t; if (e == GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_SAMPLES_EXT) { *v = samples; return; } *v = p[e == GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE ? 0 : e == GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME ? 1 : e == GL_FRAMEBUFFER_ATTACHMENT_TEXTURE_LEVEL ? 2 : 3]; }
/* Luminance, alpha and compressed ones cannot be drawn into, so they are read by drawing them */
GL GLenum glCheckFramebufferStatus(GLenum t) { struct tex *x = &tex[AT[0][1]]; (void)t; return grey(x->fmt) || x->comp ? 1 : GL_FRAMEBUFFER_COMPLETE; }
GL void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, void *px) { int i, *p = AT[0]; (void)x; (void)y; (void)f; (void)ty; for (i = 0; i < w * h; i++) memcpy((char *)px + 4 * i, &tex[p[1]].px[p[2]][p[3] ? face(p[3]) : 0], 4); }
GL void glDrawArrays(GLenum m, GLint a, GLsizei n) { int c = prg[g.i[GL_CURRENT_PROGRAM][0]].cube; (void)m; (void)a; (void)n; tex[AT[0][1]].px[0][0] = tex[g.tex[0][c]].px[blit_l][c ? blit_s : 0]; }
GL void glRenderbufferStorageMultisample(GLenum t, GLsizei s, GLenum f, GLsizei w, GLsizei h) { (void)t; (void)s; (void)f; (void)h; rbo_w[g.i[GL_RENDERBUFFER_BINDING][0]] = w; }
GL void glGetRenderbufferParameteriv(GLenum t, GLenum e, GLint *v) { int n = g.i[GL_RENDERBUFFER_BINDING][0]; (void)t; *v = e == GL_RENDERBUFFER_WIDTH || e == GL_RENDERBUFFER_HEIGHT ? rbo_w[n] : e == GL_RENDERBUFFER_RED_SIZE ? rbo_red[n] : 0; }
GL void glBlitFramebuffer(GLint a, GLint b, GLint c, GLint d, GLint e, GLint f, GLint h, GLint i, GLbitfield m, GLenum q) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)h; (void)i; (void)m; (void)q; }
/* samplers and vertex arrays */
GL void glSamplerParameteri(GLuint n, GLenum e, GLint v) { given[SAM][n] = 2; if (ti(e) >= 0) sam[n][ti(e)] = v; }
GL void glGetSamplerParameteriv(GLuint n, GLenum e, GLint *v) { *v = ti(e) >= 0 ? sam[n][ti(e)] : 0; }
#define VA vao[g.i[GL_VERTEX_ARRAY_BINDING][0]]
GL void glVertexAttribPointer(GLuint i, GLint n, GLenum t, GLboolean z, GLsizei s, const void *p) { int v[] = { VA.a[i][0], n, t, z, s, 0, VA.a[i][6], g.i[GL_ARRAY_BUFFER_BINDING][0] }; memcpy(VA.a[i], v, sizeof v); VA.p[i] = p; }
GL void glVertexAttribIPointer(GLuint i, GLint n, GLenum t, GLsizei s, const void *p) { glVertexAttribPointer(i, n, t, 0, s, p); VA.a[i][5] = 1; }
GL void glVertexAttribDivisor(GLuint i, GLuint d) { VA.a[i][6] = d; }
GL void glEnableVertexAttribArray(GLuint i) { VA.a[i][0] = 1; }
GL void glVertexAttrib4fv(GLuint i, const GLfloat *v) { memcpy(vao[0].c[i], v, 16); }
GL void glGetVertexAttribiv(GLuint i, GLenum e, GLint *v) { static const GLenum q[] = { GL_VERTEX_ATTRIB_ARRAY_ENABLED, GL_VERTEX_ATTRIB_ARRAY_SIZE, GL_VERTEX_ATTRIB_ARRAY_TYPE, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, GL_VERTEX_ATTRIB_ARRAY_STRIDE, GL_VERTEX_ATTRIB_ARRAY_INTEGER, GL_VERTEX_ATTRIB_ARRAY_DIVISOR, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING };
	int j; for (j = 0; j < 8; j++) if (q[j] == e) *v = VA.a[i][j]; }
GL void glGetVertexAttribPointerv(GLuint i, GLenum e, void **p) { (void)e; *p = (void *)VA.p[i]; }
GL void glGetVertexAttribfv(GLuint i, GLenum e, GLfloat *v) { (void)e; memcpy(v, vao[0].c[i], 16); }

/* ---- the code itself, and what it is asked ---- */
void *SDL_GL_GetProcAddress(const char *n) { return dlsym(RTLD_DEFAULT, n); }
#include "SDL_zyglstate.c"
static int bad;
static void row(int ok, const char *what, const char *said) { printf("%s%s%s%s\n", ok ? "  ok: " : "  FAIL: ", what, *said ? ": " : "", said); bad |= !ok; }
static void fresh(void) { memset(given, 0, sizeof given); memset(tex, 0, sizeof tex); memset(buf, 0, sizeof buf); memset(prg, 0, sizeof prg); memset(vao, 0, sizeof vao); memset(rbo_red, 0, sizeof rbo_red); memset(rbo_w, 0, sizeof rbo_w);
	blit_l = blit_s = 0; memset(fbo_at, 0, sizeof fbo_at); memset(sam, 0, sizeof sam); memset(&g, 0, sizeof g); err = 0; g.i[GL_UNPACK_ALIGNMENT][0] = g.i[GL_PACK_ALIGNMENT][0] = 4; glColorMask(1, 1, 1, 1); }
/* The second context a save is tried in: all there is goes aside, and comes back */
static bool other(void *to, bool on)
{
	static struct { unsigned char given[sizeof given]; __typeof__(tex) tex; __typeof__(buf) buf; __typeof__(prg) prg; __typeof__(vao) vao; __typeof__(g) g; __typeof__(fbo_at) fbo_at; __typeof__(sam) sam; __typeof__(rbo_red) red; __typeof__(rbo_w) w; } o;
#define ASIDE(X) X(o.given, given) X(o.tex, tex) X(o.buf, buf) X(o.prg, prg) X(o.vao, vao) X(o.g, g) X(o.fbo_at, fbo_at) X(o.sam, sam) X(o.red, rbo_red) X(o.w, rbo_w)
#define OUT(a, b) memcpy(&a, &b, sizeof b);
#define IN(a, b) memcpy(&b, &a, sizeof b);
	(void)to; if (on) { ASIDE(OUT) fresh(); } else { ASIDE(IN) }
	return true;
}
/* `n` textures, each with a colour and parameters of its own */
static void textures(int n) { GLuint t; unsigned c; int i; while (n--) { glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t); c = t * 2654435761u; glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &c); for (i = 0; i < 13; i++) tex[t].par[i] = (int)t + i; } }
/* One texture of a format: made with what a program gives, every level and face another colour */
static GLuint one(int fmt, GLenum ef, GLenum ty, int cube, int imm, int comp)
{
	static unsigned c = 12345; GLuint n; int l, i; GLenum t = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D; struct tex *x;
	glGenTextures(1, &n); glBindTexture(t, n); x = &tex[n];
	if (imm) glTexStorage2D(t, 2, fmt, 2, 2);
	for (l = 0; l < 2; l++) for (i = 0; i < (cube ? 6 : 1); i++) { c = c * 1103515245 + 12345; unsigned v = c >> 8 | c << 24;
		if (ef && !imm) glTexImage2D(cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + i : t, l, fmt, 2 >> l, 2 >> l, 0, ef, ty, depth(fmt) ? NULL : &v);
		else if (ef) glTexSubImage2D(cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + i : t, l, 0, 0, 2 >> l, 2 >> l, ef, ty, &v); else x->px[l][i] = v; }
	if (!ef && !imm) { x->w = x->h = 2; x->levels = 2; x->fmt = fmt; x->type = GL_UNSIGNED_NORMALIZED; x->rs = 8; }
	x->comp = comp; x->par[3] = (int)n; if (glGetError()) { printf("  FAIL: the check's own texture 0x%x is not taken\n", fmt); exit(1); }
	return n;
}
static void kinds(void)
{
	static const GLenum k[][3] = { { GL_RGBA, GL_RGBA, GL_UNSIGNED_BYTE }, { GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4 }, { GL_RGBA, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1 }, { GL_RGB, GL_RGB, GL_UNSIGNED_BYTE }, { GL_RGB, GL_RGB, GL_UNSIGNED_SHORT_5_6_5 },
		{ GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE }, { GL_RGBA4, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4 }, { GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1 }, { GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE }, { GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5 },
		{ GL_BGRA_EXT, GL_BGRA_EXT, GL_UNSIGNED_BYTE }, { GL_BGRA8_EXT, GL_BGRA_EXT, GL_UNSIGNED_BYTE }, { GL_RED, GL_RED, GL_UNSIGNED_BYTE }, { GL_R8, GL_RED, GL_UNSIGNED_BYTE }, { GL_RG, GL_RG, GL_UNSIGNED_BYTE }, { GL_RG8, GL_RG, GL_UNSIGNED_BYTE },
		{ GL_ALPHA, GL_ALPHA, GL_UNSIGNED_BYTE }, { GL_ALPHA8_EXT, GL_ALPHA, GL_UNSIGNED_BYTE }, { GL_LUMINANCE, GL_LUMINANCE, GL_UNSIGNED_BYTE }, { GL_LUMINANCE8_EXT, GL_LUMINANCE, GL_UNSIGNED_BYTE }, { GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE }, { GL_LUMINANCE8_ALPHA8_EXT, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE },
		{ GL_DEPTH_COMPONENT, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT }, { GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT }, { GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT }, { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT },
		{ GL_DEPTH_STENCIL, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8 }, { GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8 }, { GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV } };
	size_t i; int cube, sized; fresh();
	for (i = 0; i < sizeof k / sizeof *k; i++) for (cube = 0; cube < 2; cube++) { if (cube && depth(k[i][0])) continue; one(k[i][0], k[i][1], k[i][2], cube, 0, 0);
		sized = k[i][0] != GL_RGBA && k[i][0] != GL_RGB && k[i][0] != GL_RED && k[i][0] != GL_RG && k[i][0] != GL_ALPHA && k[i][0] != GL_LUMINANCE && k[i][0] != GL_LUMINANCE_ALPHA && k[i][0] != GL_BGRA_EXT && !depth(k[i][0]);
		if (sized) one(k[i][0], k[i][1], k[i][2], cube, 1, 0); }
	for (cube = 0; cube < 2; cube++) one(GL_COMPRESSED_RGB8_ETC2, 0, 0, cube, 0, 1), one(GL_COMPRESSED_RGB8_ETC2, 0, 0, cube, 1, 1);
}
static void scene(void)
{
	GLuint o, b; int i, j; unsigned char d[64] = { 9 }; fresh();
	textures(5); glGenTextures(1, &o); glBindTexture(GL_TEXTURE_2D, o); glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, 2, 2, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, d); tex[o].par[2] = 77;
	for (i = 0; i < 64; i++) d[i] = (unsigned char)(i * 7);
	glGenBuffers(1, &b); glBindBuffer(GL_ARRAY_BUFFER, b); glBufferData(GL_ARRAY_BUFFER, 64, d, 9);
	for (i = 0; i < 2; i++) { o = glCreateProgram(); glLinkProgram(o); for (j = 0; j < NU; j++) for (int k = 0; k < un(j); k++) { int v = (int)o * 1000 + j * 20 + k; memcpy(&prg[o].u[j][k], &v, 4); } }
	glGenRenderbuffers(1, &o); glBindRenderbuffer(GL_RENDERBUFFER, o); glRenderbufferStorageMultisample(GL_RENDERBUFFER, 0, GL_DEPTH_COMPONENT, 8, 8);
	glGenFramebuffers(1, &o); glBindFramebuffer(GL_FRAMEBUFFER, o); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 2, 0);
	glGenSamplers(1, &o); glSamplerParameteri(o, GL_TEXTURE_MIN_FILTER, 5);
	glGenVertexArrays(1, &o); glBindVertexArray(o); glVertexAttribPointer(1, 3, GL_FLOAT, 0, 12, NULL); glEnableVertexAttribArray(1); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b);
	for (i = 0; i < UNITS; i++) { glActiveTexture(GL_TEXTURE0 + i); glBindTexture(GL_TEXTURE_2D, i + 1); glBindSampler(i, i & 1); } glActiveTexture(GL_TEXTURE0 + 2);
	glEnable(GL_BLEND); glEnable(GL_SCISSOR_TEST); glEnable(GL_DEPTH_TEST); glUseProgram(2); glColorMask(1, 0, 1, 0); glPixelStorei(GL_UNPACK_ALIGNMENT, 2); glPixelStorei(GL_PACK_ROW_LENGTH, 3);
	glBindBufferRange(GL_UNIFORM_BUFFER, 1, b, 16, 32); glViewport(1, 2, 3, 4); glScissor(5, 6, 7, 8); glClearColor(.1f, .2f, .3f, .4f); glBlendFuncSeparate(1, 2, 3, 4); glBlendEquationSeparate(5, 6); glLineWidth(2); glDepthFunc(11); glPolygonOffset(3, 4);
	glStencilFuncSeparate(GL_FRONT, 1, 2, 3); glStencilFuncSeparate(GL_BACK, 4, 5, 6); glBindFramebuffer(GL_READ_FRAMEBUFFER, 0); err = 0;
}
static unsigned char was[sizeof given + sizeof tex + sizeof buf + sizeof prg + sizeof vao + sizeof g], now[sizeof was];
static void all(unsigned char *p) {
#define A(x) memcpy(p, &x, sizeof x), p += sizeof x
	A(given); A(tex); A(buf); A(prg); A(vao); A(g); }
/* A texture as the program sees it; a compressed one comes back as plain RGBA, not its format */
static int same_tex(const struct tex *a, const struct tex *b) { return a->target == b->target && a->w == b->w && a->h == b->h && a->levels == b->levels && a->imm == b->imm && !memcmp(a->par, b->par, sizeof a->par) && !memcmp(a->px, b->px, sizeof a->px) && (a->comp || (a->fmt == b->fmt && a->rs == b->rs)); }
static void refused(const char *what);
static void never(const char *what, int fmt) { scene(); one(fmt, 0, 0, 0, 1, 0); refused(what); }
static void refused(const char *what)
{
	char why[200] = "", said[300]; FILE *f = tmpfile(); bool r; int e;
	all(was); r = gls_save(f, other, NULL, why, sizeof why); e = glGetError(); all(now); fclose(f);
	snprintf(said, sizeof said, "%s%s%s", r ? "was saved" : why, memcmp(was, now, sizeof was) ? ", and the program's own state is not as it was" : "", e ? ", and an error is left" : "");
	row(!r && *why && !e && !memcmp(was, now, sizeof was), what, said);
}
static void held(const char *what, int want) { char s[60]; int t = top(glGenTextures, glDeleteTextures, glIsTexture); snprintf(s, sizeof s, "%d of %d", t, want); row(t == want, what, s); }
static void again(const char *what)
{
	char why[200] = "", said[300]; FILE *f = tmpfile(); bool r; int i, k, lost = 0, un_ = 0, e = 0;
	static unsigned char had[KINDS][NM]; static struct tex t2[NO_]; static struct prg p2[NO_]; static struct buf b2[NO_]; static __typeof__(g) g2; static int f2[NO_][6][4];
	all(was); r = gls_save(f, other, NULL, why, sizeof why); all(now);
	if (r && memcmp(was, now, sizeof was)) { r = false; snprintf(why, sizeof why, "the save itself changed the program's state"); }
	memcpy(had, given, sizeof had); memcpy(t2, tex, sizeof t2); memcpy(p2, prg, sizeof p2); memcpy(b2, buf, sizeof b2); memcpy(&g2, &g, sizeof g); memcpy(f2, fbo_at, sizeof f2);
	if (r) { fresh(); rewind(f); r = gls_load(f, why, sizeof why); }
	if (r) {
		for (k = 0; k < KINDS; k++) for (i = 1; i < NM; i++) lost += had[k][i] > given[k][i];
		for (i = 1; i < NO_; i++) { lost += had[TEX][i] == 2 && !same_tex(&t2[i], &tex[i]); lost += had[FBO][i] == 2 && memcmp(f2[i], fbo_at[i], sizeof *f2); lost += had[BUF][i] == 2 && memcmp(&b2[i], &buf[i], sizeof *buf); un_ += had[PRG][i] == 2 && memcmp(p2[i].u, prg[i].u, sizeof prg[i].u); }
		e = memcmp(&g2, &g, sizeof g);
	}
	fclose(f); snprintf(said, sizeof said, "%s%s%d objects lost, %d programs with other uniforms%s", r ? "" : why, r ? "" : "; ", lost, un_, e ? ", another state" : "");
	row(r && !lost && !un_ && !e, what, said);
}
int main(void)
{
	GLuint o, h[4096]; int i;
	if (!zygl_load()) return 1;
	scene(); glGenTextures(1, &o); glBindTexture(GL_TEXTURE_3D, o); refused("a 3D texture");
	scene(); tex[3].type = GL_FLOAT; refused("a float texture");
	scene(); tex[3].fmt = GL_SRGB8_ALPHA8; refused("an sRGB texture");
	scene(); tex[4].type = GL_SIGNED_NORMALIZED; refused("a signed texture");
	never("a texture of 10 bits a colour", GL_RGB10_A2); never("a signed one by its format", GL_RGBA8_SNORM); never("a texture of 16 bits a colour", GL_RGBA16_EXT);
	never("one of a format nobody named", GL_COMPRESSED_R11_EAC);
	scene(); buf[1].mapped = 1; refused("a mapped buffer");
	scene(); rbo_red[1] = 8; refused("a colour renderbuffer");
	scene(); prg[2].nobin = 1; refused("a program with no binary");
	scene(); glBindFramebuffer(GL_FRAMEBUFFER, 0); glBindTexture(GL_TEXTURE_2D, 0); o = 2; glDeleteTextures(1, &o); refused("a deleted texture that a framebuffer still draws into");
	glGenTextures(1, &o); glBindTexture(GL_TEXTURE_CUBE_MAP, o); refused("the same, its name given again to a cube");
	scene(); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 1); glBindFramebuffer(GL_FRAMEBUFFER, 0); o = 1; glDeleteRenderbuffers(1, &o); refused("a deleted renderbuffer that a framebuffer still draws into");
	scene(); vao[1].a[1][7] = 1; glBindVertexArray(0); o = 1; glDeleteBuffers(1, &o); refused("a deleted buffer that a vertex array still reads");
	scene(); samples = 4; refused("a texture drawn into with samples"); samples = 0;
	scene(); g.i[GL_CONTEXT_FLAGS][0] = GL_CONTEXT_FLAG_NO_ERROR_BIT_KHR; refused("a context that tells no errors");
	scene(); glDeleteProgram(2); refused("a deleted program that is the one in use");
	scene(); g.i[GL_PROGRAM_PIPELINE_BINDING][0] = 1; refused("a program pipeline in use");
	scene(); g.i[GL_SHADER_STORAGE_BUFFER_BINDING][0] = 1; refused("a storage buffer in use");
	scene(); indexed = 1; refused("one at an index alone"); indexed = 0;
	scene(); query = 9; refused("a query that the program holds"); query = 0;
	scene(); full = 3; refused("a load that would run out of memory"); full = 0;
	fresh(); held("no texture", 0);
	fresh(); textures(700); for (i = 0; i < 300; i++) h[i] = 101 + i; glDeleteTextures(300, h); held("700 textures, 101 to 400 of them freed", 700);
	again("the same, saved and loaded");
	fresh(); textures(40); glGenTextures(10, h); held("50 names given, 40 of them used", 50);
	fresh(); textures(3000); for (i = 0; i < 2500; i++) h[i] = 11 + i; glDeleteTextures(2500, h); glGenTextures(20, h); held("a hole of 2500, and 20 names of it given again", 3000);
	fresh(); for (i = 0; i < 900; i++) { o = glCreateProgram(); if (i == 0 || i > 800) glLinkProgram(o); } for (i = 2; i < 780; i++) glDeleteProgram(i); again("programs above a hole of 778");
	kinds(); again("a texture of each format, plain and fixed, flat and cube, and compressed");
	scene(); again("a scene with every kind of object and uniform");
	return bad;
}
