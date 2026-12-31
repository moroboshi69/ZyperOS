/* A GL that draws nothing: it writes down each call with its numbers and a
 * sum of each block of bytes, and fills what it gives back with a fixed
 * pattern. The same script, run on it directly and through the forwarder,
 * must leave the same lines. For a draw it sums the bytes of each vertex
 * that the draw uses, from a buffer or from the caller's memory, so the two
 * ways to hand over vertices must agree too. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl32_api.h"
#include "../proto.h"

static uint32_t gl32_unpack = 4, gl32_pack = 4;
static FILE *g_log;
static unsigned g_seq;

static void fake_name(const char *name)
{
	if (!g_log && !(g_log = fopen(getenv("FAKE_LOG") ? getenv("FAKE_LOG") : "/dev/null", "w"))) exit(3);
	fprintf(g_log, "%s", name);
	g_seq++;
}
static void fake_u(long long v) { fprintf(g_log, " %lld", v); }
static void fake_f(float v) { fprintf(g_log, " %a", (double)v); }
static uint32_t sum(uint32_t h, const void *data, size_t n)
{
	const unsigned char *p = data;

	while (n--) h = (h ^ *p++) * 16777619u;
	return h;
}
static void fake_blob(const void *data, size_t n)
{
	if (!data) fprintf(g_log, " null");
	else fprintf(g_log, " %zu:%08x", n, sum(2166136261u, data, n));
}
static void fake_fill(void *data, size_t n)
{
	unsigned char *p = data;
	size_t i;

	for (i = 0; i < n; i++) p[i] = (unsigned char)(i * 31 + g_seq);
}
static void fake_done(void) { fputc('\n', g_log); fflush(g_log); }
static unsigned fake_ret(void) { return g_seq * 7 + 3; }

/* ---- the calls that keep state ---------------------------------------- */

static struct { GLuint id; size_t n; unsigned char *data; } g_buf[64];
static GLuint g_array, g_element;
static struct { bool on; GLint size; GLenum type; GLsizei stride; const void *pointer; GLuint buffer; GLboolean norm; } g_at[16];

static int buf_of(GLuint id)
{
	int i;

	for (i = 0; i < 64; i++) if (g_buf[i].id == id) return i;
	for (i = 0; i < 64; i++) if (!g_buf[i].id) { g_buf[i].id = id; return i; }
	exit(4);
}

void glBindBuffer(GLenum target, GLuint buffer)
{
	/* Not written down: the server binds and unbinds by itself around
	 * vertices from the port's memory. What is bound shows in the next
	 * glBufferData and in each draw. */
	if (target == 0x8892) g_array = buffer; else if (target == 0x8893) g_element = buffer;
}

void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
	int b = buf_of(target == 0x8892 ? g_array : g_element);

	fake_name("glBufferData"); fake_u(g_buf[b].id); fake_u(target); fake_u(size); fake_blob(data, data ? (size_t)size : 0); fake_u(usage); fake_done();
	free(g_buf[b].data);
	g_buf[b].data = calloc(1, (size_t)size + 1);
	g_buf[b].n = (size_t)size;
	if (data) memcpy(g_buf[b].data, data, (size_t)size);
}

void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
	int b = buf_of(target == 0x8892 ? g_array : g_element);

	fake_name("glBufferSubData"); fake_u(g_buf[b].id); fake_u(target); fake_u(offset); fake_u(size); fake_blob(data, (size_t)size); fake_done();
	if ((size_t)offset + (size_t)size <= g_buf[b].n) memcpy(g_buf[b].data + offset, data, (size_t)size);
}

void glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
	fake_name("glDeleteBuffers"); fake_u(n); fake_blob(buffers, (size_t)n * 4); fake_done();
}

void glEnableVertexAttribArray(GLuint index) { fake_name("glEnableVertexAttribArray"); fake_u(index); fake_done(); g_at[index & 15].on = true; }
void glDisableVertexAttribArray(GLuint index) { fake_name("glDisableVertexAttribArray"); fake_u(index); fake_done(); g_at[index & 15].on = false; }

/* Not written down here: where the vertices are differs between the two
 * runs. What they are is written at the draw. */
void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer)
{
	g_at[index & 15].size = size;
	g_at[index & 15].type = type;
	g_at[index & 15].norm = normalized;
	g_at[index & 15].stride = stride;
	g_at[index & 15].pointer = pointer;
	g_at[index & 15].buffer = g_array;
}

static uint32_t vertex_sum(uint32_t h, int a, uint32_t v)
{
	size_t one = (size_t)g_at[a].size * (size_t)gl32_type_size(g_at[a].type);
	size_t step = g_at[a].stride ? (size_t)g_at[a].stride : one;
	const unsigned char *base = g_at[a].buffer ? g_buf[buf_of(g_at[a].buffer)].data + (size_t)(uintptr_t)g_at[a].pointer
	                                           : (const unsigned char *)g_at[a].pointer;

	return sum(h, base + v * step, one);
}

void glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
	int a;

	fake_name("glDrawArrays"); fake_u(mode); fake_u(count);
	for (a = 0; a < 16; a++) {
		uint32_t h = 2166136261u;
		GLsizei  v;

		if (!g_at[a].on) continue;
		for (v = 0; v < count; v++) h = vertex_sum(h, a, (uint32_t)(first + v));
		fprintf(g_log, " [%d %d %x %d %08x]", a, g_at[a].size, g_at[a].type, g_at[a].norm, h);
	}
	fake_done();
}

void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
	const unsigned char *ix = g_element ? g_buf[buf_of(g_element)].data + (size_t)(uintptr_t)indices : indices;
	int one = gl32_index_size(type), a;

	fake_name("glDrawElements"); fake_u(mode); fake_u(count); fake_u(type); fake_blob(ix, (size_t)count * (size_t)one);
	for (a = 0; a < 16; a++) {
		uint32_t h = 2166136261u;
		GLsizei  i;

		if (!g_at[a].on) continue;
		for (i = 0; i < count; i++)
			h = vertex_sum(h, a, one == 1 ? ix[i] : one == 2 ? ((const uint16_t *)(const void *)ix)[i] : ((const uint32_t *)(const void *)ix)[i]);
		fprintf(g_log, " [%d %d %x %d %08x]", a, g_at[a].size, g_at[a].type, g_at[a].norm, h);
	}
	fake_done();
}

const GLubyte *glGetString(GLenum name)
{
	fake_name("glGetString"); fake_u(name); fake_done();
	switch (name) {
	case 0x1F00: return (const GLubyte *)"Fake Vendor";
	case 0x1F01: return (const GLubyte *)"Fake Renderer";
	case 0x1F02: return (const GLubyte *)"OpenGL ES 2.0 fake";
	case 0x1F03: return (const GLubyte *)"GL_OES_texture_npot GL_FAKE_unknown GL_OES_depth24";
	case 0x8B8C: return (const GLubyte *)"OpenGL ES GLSL ES 1.00";
	}
	return NULL;
}

void glGetIntegerv(GLenum pname, GLint *data)
{
	int i, n = pname == 0x86A3 ? 3 : gl32_get_n(pname);

	fake_name("glGetIntegerv"); fake_u(pname); fake_done();
	for (i = 0; i < n; i++) data[i] = pname == 0x86A2 ? 3 : (GLint)(pname + (unsigned)i);
}

void glGetFloatv(GLenum pname, GLfloat *data)
{
	int i;

	fake_name("glGetFloatv"); fake_u(pname); fake_done();
	for (i = 0; i < gl32_get_n(pname); i++) data[i] = (GLfloat)pname / 3.0f + (GLfloat)i;
}

void glGetBooleanv(GLenum pname, GLboolean *data)
{
	int i;

	fake_name("glGetBooleanv"); fake_u(pname); fake_done();
	for (i = 0; i < gl32_get_n(pname); i++) data[i] = (GLboolean)((pname + (unsigned)i) & 1);
}

/* A vec3: three parts written, the rest left as it was */
void glGetUniformfv(GLuint program, GLint location, GLfloat *params)
{
	params[0] = (GLfloat)program; params[1] = (GLfloat)location; params[2] = 0.5f;
}

void glGetUniformiv(GLuint program, GLint location, GLint *params)
{
	params[0] = (GLint)program; params[1] = location;
}

void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length)
{
	uint32_t h = 2166136261u;
	int i;

	fake_name("glShaderSource"); fake_u(shader);
	for (i = 0; i < count; i++) h = sum(h, string[i], length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]));
	fprintf(g_log, " %08x", h);
	fake_done();
}

/* An error stays until somebody asks, as in a real GL. Not written down: the
 * server asks by itself around a buffer of indices. */
static GLenum g_fake_error;
GLenum glGetError(void) { GLenum e = g_fake_error; g_fake_error = 0; return e; }

void glEnable(GLenum cap)
{
	fake_name("glEnable"); fake_u(cap); fake_done();
	if (cap == 0x1234) g_fake_error = 0x0500;
}

/* Every program of this GL reads the arrays 0, 1 and 2 and no other. None of
 * the three questions is written down: the server asks them by itself, once
 * for a program, to learn which arrays a draw reads. */
static const char *const g_fake_attr[3] = { "a_zero", "a_one", "a_used" };

void glGetProgramiv(GLuint program, GLenum pname, GLint *params)
{
	(void)program;
	*params = pname == 0x8B89 ? 3 : (GLint)(pname & 0xff);
}

void glGetActiveAttrib(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name)
{
	(void)program;
	snprintf(name, (size_t)bufSize, "%s", g_fake_attr[index % 3]);
	if (length) *length = (GLsizei)strlen(name);
	*size = 1;
	*type = 0x8B52;
}

GLint glGetAttribLocation(GLuint program, const GLchar *name)
{
	int i;

	(void)program;
	for (i = 0; i < 3; i++) if (!strcmp(name, g_fake_attr[i])) return i;
	return 5;
}

void glPixelStorei(GLenum pname, GLint param)
{
	fake_name("glPixelStorei"); fake_u(pname); fake_u(param); fake_done();
	if (pname == 0x0CF5) gl32_unpack = (uint32_t)param; else if (pname == 0x0D05) gl32_pack = (uint32_t)param;
}

void glShaderBinary(GLsizei count, const GLuint *shaders, GLenum binaryFormat, const void *binary, GLsizei length)
{
	(void)count; (void)shaders; (void)binaryFormat; (void)binary; (void)length;
	fake_name("glShaderBinary"); fake_done();
}

void glGetVertexAttribPointerv(GLuint index, GLenum pname, void **pointer)
{
	(void)pname;
	*pointer = (void *)(uintptr_t)g_at[index & 15].pointer;
}

#include "gen_fake.inc"
