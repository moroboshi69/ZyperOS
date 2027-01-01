/* The 32-bit side's own functions, after the made ones that they call */

/* Which arrays the program in use reads, a bit each. A port may leave an
 * array enabled that its program does not read, with a pointer to memory
 * that is freed or too short by now: a driver never reads such an array, so
 * nothing here may either. Asked of the server once for a program. */
static uint32_t reads_now(void)
{
	int i;

	if (!g_cprogram) return 0;
	for (i = 0; i < GL32_PROGRAMS; i++) if (g_cprog[i].known && g_cprog[i].id == g_cprogram) return g_cprog[i].reads;
	i = g_cprog_next++ % GL32_PROGRAMS;
	g_cprog[i].id = g_cprogram;
	g_cprog[i].reads = gl32_send_gl32ProgramReads();
	g_cprog[i].known = true;
	return g_cprog[i].reads;
}

/* An enabled array that the program reads has its vertices in the port's own memory */
static bool own_arrays(void)
{
	uint32_t reads = 0;
	bool asked = false;
	int  i;

	for (i = 0; i < GL32_ATTRIBS; i++) {
		if (!g_attrib[i].on || !g_attrib[i].ours) continue;
		if (!asked) { reads = reads_now(); asked = true; }
		if (reads & (1u << i)) return true;
	}
	return false;
}

/* An enabled array that the program reads has its vertices in a buffer */
static bool buffer_arrays(void)
{
	uint32_t reads = reads_now();
	int i;

	for (i = 0; i < GL32_ATTRIBS; i++) if (g_attrib[i].on && !g_attrib[i].ours && (reads & (1u << i))) return true;
	return false;
}

/* The vertices `first` to `first + count - 1` of each array in the port's
 * own memory, side by side, to the server. False when one of them did not
 * go: the draw that needs them must then not go either, or the server
 * would draw from the vertices of an earlier draw. */
static bool arrays_send(GLint first, GLsizei count)
{
	uint32_t reads = reads_now();
	bool all = true;
	int  i;

	for (i = 0; i < GL32_ATTRIBS; i++) {
		int      one = g_attrib[i].size * gl32_type_size(g_attrib[i].type);
		GLsizei  step = g_attrib[i].stride ? g_attrib[i].stride : one, v;
		const unsigned char *from = g_attrib[i].pointer;
		unsigned char *packed;

		if (!g_attrib[i].on || !g_attrib[i].ours || !(reads & (1u << i))) continue;
		/* Enabled, read by the program, and nothing to send (a port may leave such an array on that
		 * its program does not read): the server is told, and decides by the program */
		if (!from) { gl32_send_gl32AttribNone((GLuint)i); continue; }
		/* In 64 bits, and against what one record holds, before any memory is asked for */
		if (one <= 0 || g_attrib[i].size < 1 || g_attrib[i].size > 4 ||
		    (uint64_t)count * (uint64_t)one > g_ring_bytes - 64u) { gl32_fail(0x0505); all = false; continue; }
		if (step == one) {
			gl32_send_gl32AttribData((GLuint)i, g_attrib[i].size, g_attrib[i].type, g_attrib[i].normalized, count,
			                         from + (size_t)first * (size_t)step);
			continue;
		}
		if (!(packed = malloc((size_t)count * (size_t)one + 1))) { gl32_fail(0x0505); all = false; continue; }
		for (v = 0; v < count; v++) memcpy(packed + (size_t)v * (size_t)one, from + (size_t)(first + v) * (size_t)step, (size_t)one);
		gl32_send_gl32AttribData((GLuint)i, g_attrib[i].size, g_attrib[i].type, g_attrib[i].normalized, count, packed);
		free(packed);
	}
	return all;
}

GL32_API void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer)
{
	if (index < GL32_ATTRIBS) {
		g_attrib[index].ours = g_array == 0;
		g_attrib[index].size = size;
		g_attrib[index].type = type;
		g_attrib[index].normalized = normalized;
		g_attrib[index].stride = stride;
		g_attrib[index].pointer = pointer;
		/* The port's own memory: its bytes go at the draw */
		if (g_array == 0) return;
	}
	gl32_send_gl32VertexAttribOffset(index, size, type, normalized, stride, (GLuint)(uintptr_t)pointer);
}

GL32_API void glGetVertexAttribPointerv(GLuint index, GLenum pname, void **pointer)
{
	if (index >= GL32_ATTRIBS || pname != 0x8645 || !pointer) { gl32_fail(0x0501); return; }   /* VERTEX_ATTRIB_ARRAY_POINTER */
	*pointer = (void *)(uintptr_t)g_attrib[index].pointer;
}

GL32_API void glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
	if (first >= 0 && count > 0 && own_arrays()) {
		if (buffer_arrays()) {
			/* Some arrays in the port's memory and some in buffers: the buffers'
			 * are read from `first` on, so the draw keeps its first, and the
			 * port's own go from vertex 0, to stand at the same numbers */
			if ((uint64_t)first + (uint64_t)count > 0x7fffffffu || !arrays_send(0, first + count)) return;
		} else {
			if (!arrays_send(first, count)) return;
			first = 0;
		}
	}
	gl32_send_glDrawArrays(mode, first, count);
}

GL32_API void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
	int one = gl32_index_size(type);
	const unsigned char *at = indices;

	if (g_element) {
		struct shadow *s = shadow_of(g_element, false);
		size_t off = (size_t)(uintptr_t)indices;

		at = NULL;
		if (s && one > 0 && count > 0 && (uint64_t)off + (uint64_t)count * (uint64_t)one <= s->n) at = s->data + off;
	}
	if (count > 0 && one > 0 && own_arrays()) {
		uint32_t top = 0;
		GLsizei  i;

		if (!at) {
			static bool said;

			if (!said)
				fprintf(stderr, "gl32: a draw was not made: its vertices are in the port's memory and its indices in a buffer "
				        "whose bytes are not known here (filled as an array buffer). The picture may miss a part (said once)\n");
			said = true;
			gl32_fail(0x0502);
			return;
		}
		for (i = 0; i < count; i++) {
			uint32_t v = one == 1 ? at[i] : one == 2 ? ((const uint16_t *)(const void *)at)[i] : ((const uint32_t *)(const void *)at)[i];

			if (v > top) top = v;
		}
		/* From vertex 0, so that the indices stay as they are. An index that
		 * no array of a port can have is a broken draw, and is not made */
		if (top >= 0x7ffffffeu || !arrays_send(0, (GLsizei)(top + 1))) { gl32_fail(0x0502); return; }
	}
	if (g_element) gl32_send_gl32DrawElementsOffset(mode, count, type, (GLuint)(uintptr_t)indices);
	else gl32_send_gl32DrawElementsData(mode, count, type, indices);
}

GL32_API void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length)
{
	size_t n = 0, at = 0;
	char  *all;
	int    i;

	if (count < 0 || !string) { gl32_fail(0x0501); return; }
	for (i = 0; i < count; i++) n += string[i] ? (length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i])) : 0;
	if (!(all = malloc(n + 1))) { gl32_fail(0x0505); return; }
	for (i = 0; i < count; i++) {
		size_t k = string[i] ? (length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i])) : 0;

		memcpy(all + at, string[i], k);
		at += k;
	}
	all[at] = '\0';
	gl32_send_gl32ShaderSource(shader, all);
	free(all);
}

GL32_API void glShaderBinary(GLsizei count, const GLuint *shaders, GLenum binaryFormat, const void *binary, GLsizei length)
{
	/* No binary format is offered (glGet says 0), so every one is unknown */
	(void)count; (void)shaders; (void)binaryFormat; (void)binary; (void)length;
	gl32_fail(0x0500);
}

GL32_API GLenum glGetError(void)
{
	GLenum e = g_error;

	if (e) { g_error = 0; return e; }
	return gl32_send_gl32GetError();
}

GL32_API const GLubyte *glGetString(GLenum name)
{
	static char *kept[5];
	static const GLenum names[5] = { 0x1F00, 0x1F01, 0x1F02, 0x1F03, 0x8B8C };  /* VENDOR, RENDERER, VERSION, EXTENSIONS, SHADING_LANGUAGE_VERSION */
	enum { MAX = 16384 };
	int i;

	for (i = 0; i < 5 && names[i] != name; i++) ;
	if (i == 5) { gl32_fail(0x0500); return NULL; }
	if (!kept[i] && (kept[i] = calloc(1, MAX)) && gl32_send_gl32GetString(name, MAX - 1, kept[i]) < 0) {
		free(kept[i]);
		kept[i] = NULL;
	}
	return (const GLubyte *)kept[i];
}

GL32_API void glGetIntegerv(GLenum pname, GLint *data)
{
	GLint all[GL32_GET_MAX], n = gl32_send_gl32GetIntegerv(pname, all);

	if (data && n > 0 && n <= GL32_GET_MAX) memcpy(data, all, (size_t)n * 4);
}

GL32_API void glGetFloatv(GLenum pname, GLfloat *data)
{
	GLfloat all[GL32_GET_MAX];
	GLint   n = gl32_send_gl32GetFloatv(pname, all);

	if (data && n > 0 && n <= GL32_GET_MAX) memcpy(data, all, (size_t)n * 4);
}

GL32_API void glGetBooleanv(GLenum pname, GLboolean *data)
{
	GLboolean all[GL32_GET_MAX];
	GLint     n = gl32_send_gl32GetBooleanv(pname, all);

	if (data && n > 0 && n <= GL32_GET_MAX) memcpy(data, all, (size_t)n);
}

GL32_API void glGetUniformfv(GLuint program, GLint location, GLfloat *params)
{
	GLfloat all[16];
	GLint   n = gl32_send_gl32GetUniformfv(program, location, all);

	if (params && n > 0 && n <= 16) memcpy(params, all, (size_t)n * 4);
}

GL32_API void glGetUniformiv(GLuint program, GLint location, GLint *params)
{
	GLint all[16], n = gl32_send_gl32GetUniformiv(program, location, all);

	if (params && n > 0 && n <= 16) memcpy(params, all, (size_t)n * 4);
}
