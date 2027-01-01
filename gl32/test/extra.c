/* What the script cannot show by a comparison: the forwarder's own rules.
 * Runs through the forwarder only. "ok" lines; the first fault ends it. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include "gl32_api.h"
#include "../proto.h"
#include "../client.h"

extern pid_t gl32_server;
int gl32_screen(int *w, int *h);

static int g_faults;

/* The first fault ends it; with EXTRA_ALL set every row is run, to see which ones an older build fails */
static void must(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok" : "FAULT", what);
	fflush(stdout);
	if (ok) return;
	g_faults++;
	if (!getenv("EXTRA_ALL")) exit(1);
}

int main(int argc, char **argv)
{
	static unsigned char big[2048 * 2048 * 4];
	static GLfloat many[70000 * 4];
	GLfloat  one[4] = { 1, 2, 3, 4 };
	GLint    iv[4];
	GLfloat  f[4] = { 9, 9, 9, 9 };
	const char *ext;
	uint32_t *w;
	int i;

	if (gl32_connect() != 0) return 2;
	if (argc > 1 && !strcmp(argv[1], "server-dies")) {
		/* The port must end by itself, with exit status 70 and a line in its log */
		kill(gl32_server, SIGKILL);
		for (;;) glFinish();
	}
	if (argc > 1 && !strcmp(argv[1], "atlas")) {
		/* With the ring as a handheld has it (32 MB): a 2048 x 2048 RGBA picture, 16 MB of pixels, goes in one call */
		glTexImage2D(0x0DE1, 0, 0x1908, 2048, 2048, 0, 0x1908, 0x1401, big);
		must(glGetError() == 0, "a 2048 x 2048 RGBA picture is sent");
		glFinish();
		return g_faults != 0;
	}
	if (argc > 1 && !strcmp(argv[1], "window")) {
		/* The run sets SDL_VIDEODRIVER to a driver the server's display does not have */
		int sw = 0, sh = 0;

		must(gl32_screen(&sw, &sh) == 1 && sw == 640 && sh == 480, "the server gets its window though the port handed down a display driver it does not have");
		return g_faults != 0;
	}
	glGetUniformfv(1, 2, f);
	must(f[0] == 1 && f[1] == 2 && f[2] == 0.5f && f[3] == 9, "a uniform's value comes back with its own count of parts");
	ext = (const char *)glGetString(0x1F03);
	must(ext && strstr(ext, "GL_OES_texture_npot") && strstr(ext, "GL_OES_depth24") && !strstr(ext, "GL_FAKE_unknown"),
	     "only the known extensions are offered");
	glShaderBinary(0, NULL, 0, NULL, 0);
	must(glGetError() == 0x0500 && glGetError() == 0, "an error found on the 32-bit side is given once");
	glGetIntegerv(0x8DF9, &i);
	must(i == 0, "no shader binary format is offered");

	/* Broken records, written as a broken port could: the server must not make them, and must live */
	w = gl32_begin(9999, 16, 0); w[0] = w[1] = w[2] = w[3] = 0xdeadbeef; gl32_end();
	must(glGetError() == 0x0501 && glGetError() == 0, "an unknown call is not made");
	w = gl32_begin(GL32_OP_glBufferData, 20, 0);   /* with a block that says it is 1 GB long */
	w[0] = 0x8892; w[1] = 64; w[2] = 0x88E4; w[3] = 0x40000000; w[4] = 0; gl32_end();
	must(glGetError() == 0x0501, "a block longer than its record is not read");
	w = gl32_begin(GL32_OP_glBufferData, 24, 0);   /* of 4096 bytes with 4 bytes sent */
	w[0] = 0x8892; w[1] = 4096; w[2] = 0x88E4; w[3] = 4; w[4] = 0; w[5] = 0; gl32_end();
	must(glGetError() == 0x0501, "a block shorter than the call needs is not read");
	glReadPixels(0, 0, 100000, 100000, 0x1908, 0x1401, big);
	must(glGetError() == 0x0501, "an answer larger than the answer memory is not written");
	glTexImage2D(0x0DE1, 0, 0x1908, 8, 8, 0, 0x9999, 0x1401, big);
	must(glGetError() == 0x0501, "an image of an unknown format is not read");

	glTexImage2D(0x0DE1, 0, 0x1908, 20000, 1, 0, 0x1908, 0x1401, big);
	must(glGetError() == 0x0501, "a picture with a side over 16384 is not read");

	/* Only OpenGL ES 2.0's own two names of glPixelStorei reach the driver */
	glPixelStorei(0x0D03, 1000000);     /* PACK_SKIP_ROWS: OpenGL ES 3's, it would move where glReadPixels writes */
	must(glGetError() == 0x0500, "glPixelStorei with a name of OpenGL ES 3 is refused");
	glPixelStorei(0x0CF2, 4096);        /* UNPACK_ROW_LENGTH */
	must(glGetError() == 0x0500, "and so is the row length for reading a picture");
	glPixelStorei(0x0CF5, 3);
	must(glGetError() == 0x0501, "an alignment that is none is refused");
	glPixelStorei(0x0CF5, 1);
	glPixelStorei(0x0CF5, 4);
	must(glGetError() == 0, "the two alignments pass");
	must(!strcmp((const char *)glGetString(0x1F02), "OpenGL ES 2.0 gl32"), "the version the port reads is OpenGL ES 2.0, whatever the driver has");
	iv[0] = 77;
	glGetIntegerv(0x821B, iv);
	must(glGetError() == 0x0500 && iv[0] == 77, "OpenGL ES 3's question for its version is refused");

	/* Vertices from this program's memory. Every program of the test's GL reads the arrays 0, 1 and 2 and no other */
	glUseProgram(7);
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(2, 4, 0x1406, 0, 0, one);
	glDrawArrays(0, 0, 1);              /* one vertex, kept by the server */
	must(glGetError() == 0, "a draw of one vertex from this program's memory");
	glVertexAttribPointer(2, 4, 0x1406, 0, 0, many);
	glDrawArrays(4, 0, 70000);          /* 1.12 MB of vertices: more than this run's ring of 1 MB */
	must(glGetError() == 0x0505, "vertices too large to send: the draw is refused here");
	/* And by records written by hand, as a broken port could: the server holds one vertex of array 2 */
	glVertexAttribPointer(2, 4, 0x1406, 0, 0, one);
	glDrawArrays(0, 0, 1);
	w = gl32_begin(GL32_OP_glDrawArrays, 12, 0); w[0] = 4; w[1] = 0; w[2] = 1000; gl32_end();
	must(glGetError() == 0x0502, "a draw of 1000 vertices over a copy of one is not made by the server");
	w = gl32_begin(GL32_OP_gl32DrawElementsData, 12 + 4 + 4, 0);
	w[0] = 0; w[1] = 2; w[2] = 0x1403; w[3] = 4; w[4] = 0xea600000u;   /* two indices: 0 and 60000 */
	gl32_end();
	must(glGetError() == 0x0502, "an index of 60000 over a copy of one vertex is not drawn");
	w = gl32_begin(GL32_OP_gl32VertexAttribOffset, 24, 0);
	w[0] = 1; w[1] = 4; w[2] = 0x1406; w[3] = 0; w[4] = 0; w[5] = 0x1000; gl32_end();
	must(glGetError() == 0x0502, "an offset with no array buffer bound is not taken for an address");
	w = gl32_begin(GL32_OP_gl32DrawElementsOffset, 16, 0); w[0] = 4; w[1] = 3; w[2] = 0x1403; w[3] = 0; gl32_end();
	must(glGetError() == 0x0502, "indices by offset with no index buffer bound are not drawn");
	/* A call that the driver would refuse must change none of the server's notes: array 2 is still a copy of one vertex */
	glBindBuffer(0x8892, 3);
	glBufferData(0x8892, 64, big, 0x88E4);
	w = gl32_begin(GL32_OP_gl32VertexAttribOffset, 24, 0);
	w[0] = 2; w[1] = 5; w[2] = 0x1406; w[3] = 0; w[4] = 0; w[5] = 0; gl32_end();     /* 5 parts a vertex: no such size */
	must(glGetError() == 0x0501, "an offset with a size that is none is refused");
	glBindBuffer(0x8892, 0);
	w = gl32_begin(GL32_OP_glDrawArrays, 12, 0); w[0] = 4; w[1] = 0; w[2] = 1000; gl32_end();
	must(glGetError() == 0x0502, "and the array it was for is still the copy of one vertex: 1000 are not drawn");
	w = gl32_begin(GL32_OP_glDrawArrays, 12, 0); w[0] = 4; w[1] = 0xffffffffu; w[2] = 1; gl32_end();
	must(glGetError() == 0x0501, "a draw that starts before the first vertex is refused");
	/* An array left enabled with no pointer */
	glEnableVertexAttribArray(5);
	glDrawArrays(0, 0, 1);
	must(glGetError() == 0, "an enabled array with no pointer that the program does not read does not stop the draw");
	glVertexAttribPointer(5, 4, 0x1406, 0, 0, NULL);
	glDrawArrays(0, 0, 1);
	must(glGetError() == 0, "nor does one whose pointer is NULL");
	glDisableVertexAttribArray(5);
	glVertexAttribPointer(2, 4, 0x1406, 0, 0, NULL);
	glDrawArrays(0, 0, 1);
	must(glGetError() == 0x0502, "an enabled array with no vertices that the program reads: the draw is not made");
	glDrawArrays(0, 0, 1);
	must(glGetError() == 0x0502, "and not the second time either");
	glVertexAttribPointer(2, 4, 0x1406, 0, 0, one);
	glBindBuffer(0x8F37, 9);            /* COPY_WRITE_BUFFER, OpenGL ES 3's */
	must(glGetError() == 0x0500, "a buffer target of OpenGL ES 3 is refused");
	glBindBuffer(0x8893, 8);
	glBufferData(0x8893, 6, big, 0x88E4);
	glBufferData(0x8893, 6, big, 0x1234);
	must(glGetError() == 0x0500, "indices with a usage that is none are refused before the driver");
	glBindBuffer(0x8893, 0);
	/* An error the port made earlier and never asked about must not be taken for the index buffer's */
	glEnable(0x1234);
	glBindBuffer(0x8893, 6);
	glBufferData(0x8893, 6, big, 0x88E4);
	glDrawElements(1, 2, 0x1403, (const void *)0);
	must(glGetError() == 0x0500 && glGetError() == 0, "an older error of the port is kept for it, and the indices filled after it are drawn");
	glBindBuffer(0x8893, 0);
	/* An array that the program does not read, left on with a pointer to memory that is not there any more */
	glEnableVertexAttribArray(7);
	glVertexAttribPointer(7, 4, 0x1406, 0, 0, (const void *)16);
	glDrawArrays(0, 0, 1);
	must(glGetError() == 0, "an array the program does not read is not copied, whatever its pointer is");
	glDisableVertexAttribArray(7);
	/* An index buffer filled as an array buffer, then used with vertices from memory: its indices are not known */
	glBindBuffer(0x8893, 9);
	glBufferData(0x8893, 6, big, 0x88E4);
	glBindBuffer(0x8892, 9);
	glBufferData(0x8892, 6, big, 0x88E4);
	glBindBuffer(0x8892, 0);
	glDrawElements(4, 3, 0x1403, (const void *)0);
	must(glGetError() == 0x0502, "indices in a buffer that was filled as an array buffer: not drawn with vertices from memory");
	glBindBuffer(0x8893, 0);
	glDisableVertexAttribArray(2);
	glUseProgram(0);

	/* A record as large as the ring takes, and one step over (this run's ring is 1 MB) */
	glTexImage2D(0x0DE1, 0, 0x1908, 3013, 87, 0, 0x1908, 0x1401, big);     /* 1,048,524 bytes of pixels */
	must(glGetError() == 0, "the largest picture the ring takes is sent");
	glTexImage2D(0x0DE1, 0, 0x1908, 3692, 71, 0, 0x1908, 0x1401, big);     /* 1,048,528 */
	must(glGetError() == 0x0505, "four bytes more are refused on the 32-bit side");

	/* The ring goes round many times (the run sets it to 1 MB), with small and large records */
	for (i = 0; i < 300000; i++) {
		glUniform4f(i, 1.0f, 2.0f, 3.0f, 4.0f);
		if (i % 50000 == 0) glTexImage2D(0x0DE1, 0, 0x1908, 256, 128, 0, 0x1908, 0x1401, big);
	}
	glTexImage2D(0x0DE1, 0, 0x1908, 1024, 1024, 0, 0x1908, 0x1401, big);
	must(glGetError() == 0x0505, "a block larger than the ring is refused on the 32-bit side");
	must(glCreateProgram() != 0 && glGetError() == 0, "after 300000 calls round the ring the answers still fit their calls");
	glFinish();
	return g_faults != 0;
}
