/* One list of GL calls, built twice: on fake.c directly, and through the
 * forwarder (-DFORWARD) with fake.c behind the server. What fake.c writes
 * down and what this prints must be the same in both. Every kind of call is
 * here: plain numbers, floats, blocks in, blocks out, strings, a NULL,
 * images with each alignment, vertices from buffers and from this
 * program's memory, indices of each size from both places. */
#include <stdio.h>
#include <string.h>

#include "gl32_api.h"
#ifdef FORWARD
int gl32_connect(void);
#endif

static void show(const char *what, const void *data, size_t n)
{
	const unsigned char *p = data;
	unsigned h = 2166136261u;

	while (n--) h = (h ^ *p++) * 16777619u;
	printf("%s %08x\n", what, h);
}

int main(void)
{
	static unsigned char image[64 * 64 * 4], back[40 * 30 * 4];
	static const char *const src[3] = { "void main() {", " gl_Position = vec4(0.0);", " }" };
	static const GLint len[3] = { -1, 25, -1 };
	GLfloat  verts[4 * 5], m[16], f4[4] = { 0 };
	GLshort  shorts[6 * 2];
	GLubyte  ib[6] = { 0, 1, 2, 2, 1, 3 };
	GLushort is[6] = { 3, 2, 1, 1, 2, 0 };
	GLuint   ii[3] = { 0, 3, 1 }, ids[4] = { 0 }, got[4] = { 0 };
	GLint    iv[4] = { 0 }, n = 0, range[2] = { 0 }, prec = 0;
	GLsizei  count = 0;
	GLenum   type = 0;
	GLboolean bv[4] = { 0 };
	char     text[64] = "";
	const char *name;
	GLushort two = 2;
	unsigned i;

#ifdef FORWARD
	if (gl32_connect() != 0) return 2;
#endif
	for (i = 0; i < sizeof image; i++) image[i] = (unsigned char)(i * 13 + 5);
	for (i = 0; i < 20; i++) verts[i] = (GLfloat)i * 0.25f - 1.0f;
	for (i = 0; i < 12; i++) shorts[i] = (GLshort)(i * 100 - 300);
	for (i = 0; i < 16; i++) m[i] = (GLfloat)i / 7.0f;

	name = (const char *)glGetString(0x1F00); show("vendor", name, strlen(name));
	name = (const char *)glGetString(0x1F01); show("renderer", name, strlen(name));
	glViewport(0, 0, 640, 480);
	glClearColor(0.1f, 0.2f, 0.3f, 1.0f);
	glClearDepthf(1.0f);
	glClear(0x4100);
	glColorMask(1, 0, 1, 1);
	glGetIntegerv(0x0BA2, iv); show("viewport", iv, sizeof iv);
	glGetIntegerv(0x0D33, iv); show("max texture", iv, 4);
	glGetFloatv(0x846E, f4); show("line range", f4, 8);
	glGetBooleanv(0x0C23, bv); show("color mask", bv, 4);
	printf("error %x\n", glGetError());

	/* Shaders and programs */
	n = (GLint)glCreateShader(0x8B31); printf("shader %d\n", n);
	glShaderSource((GLuint)n, 3, src, len);
	glShaderSource((GLuint)n, 1, src, NULL);
	glCompileShader((GLuint)n);
	glGetShaderiv((GLuint)n, 0x8B81, iv); show("compiled", iv, 4);
	glGetShaderInfoLog((GLuint)n, sizeof text, &count, text); show("log", text, sizeof text); show("log length", &count, 4);
	glGetShaderInfoLog((GLuint)n, sizeof text, NULL, text); show("log again", text, sizeof text);
	glGetShaderPrecisionFormat(0x8B30, 0x8DF2, range, &prec); show("range", range, 8); show("precision", &prec, 4);
	i = glCreateProgram(); printf("program %u\n", i);
	glAttachShader(i, (GLuint)n);
	glBindAttribLocation(i, 0, "a_position");
	glLinkProgram(i);
	glUseProgram(i);
	printf("uniform %d\n", glGetUniformLocation(i, "u_matrix"));
	printf("attrib %d\n", glGetAttribLocation(i, "a_color"));
	glGetActiveUniform(i, 0, sizeof text, &count, &n, &type, text); show("active", text, sizeof text); show("active size", &n, 4); show("active type", &type, 4);
	glGetAttachedShaders(i, 4, &count, got); show("attached", got, sizeof got);
	glUniform1i(2, 7);
	glUniform4f(3, 0.5f, -0.5f, 2.0f, 1.0f);
	glUniform3fv(4, 2, verts);
	glUniform2iv(5, 2, iv);
	glUniformMatrix4fv(6, 1, 0, m);
	glUniformMatrix2fv(7, 2, 0, m);
	glVertexAttrib3f(2, 1.0f, 2.0f, 3.0f);
	glVertexAttrib4fv(3, f4);
	printf("is program %d\n", glIsProgram(i));

	/* Textures and images, each alignment */
	glGenTextures(4, ids); show("textures", ids, sizeof ids);
	glActiveTexture(0x84C0);
	glBindTexture(0x0DE1, 5);
	glTexParameteri(0x0DE1, 0x2801, 0x2601);
	glTexParameterf(0x0DE1, 0x2800, 9729.0f);
	glTexParameterfv(0x0DE1, 0x2802, f4);
	glTexImage2D(0x0DE1, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, image);
	glTexImage2D(0x0DE1, 0, 0x1908, 256, 256, 0, 0x1908, 0x1401, NULL);
	glPixelStorei(0x0CF5, 1);
	glTexImage2D(0x0DE1, 0, 0x1907, 33, 7, 0, 0x1907, 0x1401, image);
	glPixelStorei(0x0CF5, 8);
	glTexSubImage2D(0x0DE1, 0, 1, 2, 33, 7, 0x1907, 0x1401, image);
	glPixelStorei(0x0CF5, 4);
	glTexSubImage2D(0x0DE1, 0, 0, 0, 31, 5, 0x1907, 0x8363, image);
	glTexImage2D(0x0DE1, 0, 0x190A, 17, 3, 0, 0x190A, 0x1401, image);
	glCompressedTexImage2D(0x0DE1, 0, 0x8D64, 16, 16, 0, 128, image);
	glGenerateMipmap(0x0DE1);
	glGetTexParameteriv(0x0DE1, 0x2801, iv); show("filter", iv, 4);
	glDeleteTextures(2, ids);

	/* Frame buffers and reading back */
	glGenFramebuffers(1, ids); glBindFramebuffer(0x8D40, 3);
	glGenRenderbuffers(1, ids); glBindRenderbuffer(0x8D41, 4);
	glRenderbufferStorage(0x8D41, 0x81A5, 320, 240);
	glFramebufferRenderbuffer(0x8D40, 0x8D00, 0x8D41, 4);
	glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, 5, 0);
	printf("status %x\n", glCheckFramebufferStatus(0x8D40));
	glReadPixels(0, 0, 40, 30, 0x1908, 0x1401, back); show("pixels", back, sizeof back);
	glPixelStorei(0x0D05, 1);
	glReadPixels(2, 3, 13, 5, 0x1907, 0x1401, back); show("pixels rgb", back, 13 * 5 * 3);
	glPixelStorei(0x0D05, 4);

	/* Vertices in buffers */
	glBindBuffer(0x8892, 1);
	glBufferData(0x8892, sizeof verts, verts, 0x88E4);
	glBufferSubData(0x8892, 8, 16, m);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, 0x1406, 0, 20, (const void *)0);
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 2, 0x1406, 0, 20, (const void *)12);
	glDrawArrays(4, 0, 3);
	glDrawArrays(5, 1, 3);
	glBindBuffer(0x8893, 2);
	glBufferData(0x8893, sizeof is, is, 0x88E4);
	glDrawElements(4, 6, 0x1403, (const void *)0);
	glDrawElements(4, 3, 0x1403, (const void *)6);

	/* Vertices in this program's memory, with index buffer 2 still bound */
	glBindBuffer(0x8892, 0);
	glVertexAttribPointer(0, 3, 0x1406, 0, 20, verts);
	glVertexAttribPointer(1, 2, 0x1402, 1, 0, shorts);
	glDrawArrays(4, 0, 3);
	glDrawArrays(6, 1, 3);
	glDrawElements(4, 6, 0x1403, (const void *)0);
	glBufferSubData(0x8893, 0, 2, &two);
	glDrawElements(4, 6, 0x1403, (const void *)0);
	/* And the indices in this program's memory too, of each size */
	glBindBuffer(0x8893, 0);
	glDrawElements(4, 6, 0x1401, ib);
	glDrawElements(4, 6, 0x1403, is);
	glDrawElements(4, 3, 0x1405, ii);
	/* One array from a buffer, one from memory */
	glBindBuffer(0x8892, 1);
	glVertexAttribPointer(0, 3, 0x1406, 0, 20, (const void *)0);
	glDrawElements(4, 6, 0x1401, ib);
	/* The same mix drawn from the second vertex on: both arrays must be read at the same vertex numbers */
	glDrawArrays(4, 1, 3);
	glDrawArrays(5, 2, 2);
	glDisableVertexAttribArray(1);
	glDrawArrays(4, 0, 3);
	glGenBuffers(2, ids); show("buffers", ids, 8);
	ids[0] = 1; ids[1] = 2;
	glDeleteBuffers(2, ids);

	/* State */
	glEnable(0x0BE2); glBlendFunc(0x0302, 0x0303); glBlendFuncSeparate(1, 0, 0x0302, 0x0303); glBlendEquation(0x8006);
	glBlendColor(0.25f, 0.5f, 0.75f, 1.0f); glDepthFunc(0x0203); glDepthMask(1); glDepthRangef(0.0f, 1.0f);
	glScissor(1, 2, 3, 4); glStencilFuncSeparate(0x0404, 0x0207, 1, 0xff); glStencilOp(0x1E00, 0x1E00, 0x1E01);
	glStencilMask(0xffffffffu); glPolygonOffset(1.5f, -2.0f); glLineWidth(2.0f); glSampleCoverage(0.5f, 1);
	glCullFace(0x0405); glFrontFace(0x0901); glHint(0x8192, 0x1102); glDisable(0x0BE2);
	printf("enabled %d\n", glIsEnabled(0x0B71));
	glFlush();
	printf("error %x\n", glGetError());
	glFinish();
	return 0;
}
