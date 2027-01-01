/* The server's own part of the calls that are not plain GL calls. It comes
 * before the made readers, which call these by name. */

static GLuint g_array, g_element;      /* the buffers bound now */
/* Each array: enabled; a pointer was given; its vertices are a copy here,
 * from the port's own memory, and how many of them; or the buffer its
 * offset is into */
static struct { bool on, set, own; void *data; uint32_t n; GLuint buffer; } g_at[16];
/* The index buffers' bytes, kept here too: a draw that takes vertices from
 * the copies above must know its largest index before the driver reads */
static struct shadow { GLuint id; size_t n; unsigned char *data; } *g_shadow;
static int g_shadows;
/* The program in use, and for the last few programs which arrays they read */
static GLuint g_program;
static struct { GLuint id; uint32_t reads; bool known; } g_prog[64];
static int g_prog_next;

/* The notes here follow the driver's state. So a call that the driver would
 * refuse is refused here first, with no note changed: where the two part,
 * a later check passes on a state the driver does not have. */
static void refuse(GLenum error) { if (!g_error) g_error = error; }

static struct shadow *shadow_of(GLuint id, bool make)
{
	struct shadow *more;
	int i;

	for (i = 0; i < g_shadows; i++) if (g_shadow[i].id == id) return &g_shadow[i];
	if (!make || !(more = realloc(g_shadow, (size_t)(g_shadows + 1) * sizeof *g_shadow))) return NULL;
	g_shadow = more;
	g_shadow[g_shadows] = (struct shadow){ id, 0, NULL };
	return &g_shadow[g_shadows++];
}

static void shadow_drop(GLuint id)
{
	struct shadow *s = shadow_of(id, false);

	if (s) { free(s->data); *s = g_shadow[--g_shadows]; }
}

/* What the port did wrong before and never asked about: taken now and kept
 * for it, so that the question after a call here answers for that call alone */
static void errors_before(void)
{
	GLenum e;
	int turns = 8;

	while (turns-- > 0 && (e = glGetError())) refuse(e);
}

static bool buffer_target(GLenum target) { return target == GL_ARRAY_BUFFER || target == GL_ELEMENT_ARRAY_BUFFER; }

/* Only OpenGL ES 2.0's two targets: a driver that knows more would let a
 * buffer be filled through a target that nothing here follows */
static void gl32_g_glBindBuffer(GLenum target, GLuint buffer)
{
	if (!buffer_target(target)) { refuse(GL_INVALID_ENUM); return; }
	glBindBuffer(target, buffer);
	if (target == GL_ARRAY_BUFFER) g_array = buffer;
	else g_element = buffer;
}

static void gl32_g_glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
	struct shadow *s;
	GLenum e;

	if (!buffer_target(target) || (usage != 0x88E0 && usage != 0x88E4 && usage != 0x88E8)) { refuse(GL_INVALID_ENUM); return; }
	if (size < 0) { refuse(GL_INVALID_VALUE); return; }
	if (target == GL_ARRAY_BUFFER) {
		/* Written as an array buffer: what it holds as indices is not known any more */
		if (g_array) shadow_drop(g_array);
		glBufferData(target, size, data, usage);
		return;
	}
	if (!g_element) { glBufferData(target, size, data, usage); return; }
	/* Indices: into this program's own copy first, and the driver gets the
	 * copy, so both hold the same bytes whatever the other side does to the ring */
	shadow_drop(g_element);
	if (!(s = shadow_of(g_element, true)) || !(s->data = calloc(1, (size_t)size + 1))) {
		shadow_drop(g_element);
		refuse(GL_OUT_OF_MEMORY);
		return;
	}
	s->n = (size_t)size;
	if (data) memcpy(s->data, data, s->n);
	errors_before();
	glBufferData(target, size, data ? s->data : NULL, usage);
	/* Refused by the driver after all (no memory): its buffer is not as the copy is */
	if ((e = glGetError())) { shadow_drop(g_element); refuse(e); }
}

static void gl32_g_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
	struct shadow *s;
	GLenum e;

	if (!buffer_target(target)) { refuse(GL_INVALID_ENUM); return; }
	if (offset < 0 || size < 0) { refuse(GL_INVALID_VALUE); return; }
	if (target == GL_ARRAY_BUFFER) {
		if (g_array) shadow_drop(g_array);
		glBufferSubData(target, offset, size, data);
		return;
	}
	if (!g_element || !(s = shadow_of(g_element, false))) { glBufferSubData(target, offset, size, data); return; }
	/* A part outside the buffer: the driver refuses it too */
	if ((uint64_t)offset + (uint64_t)size > s->n) { refuse(GL_INVALID_VALUE); return; }
	memcpy(s->data + offset, data, (size_t)size);
	errors_before();
	glBufferSubData(target, offset, size, s->data + offset);
	if ((e = glGetError())) { shadow_drop(g_element); refuse(e); }
}

static void gl32_s_glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
	GLsizei i;
	int a;

	for (i = 0; buffers && i < n; i++) {
		if (!buffers[i]) continue;
		shadow_drop(buffers[i]);
		if (buffers[i] == g_array) g_array = 0;
		if (buffers[i] == g_element) g_element = 0;
		/* OpenGL ES takes the buffer from an array that used it: its offset would be an address now */
		for (a = 0; a < 16; a++) if (g_at[a].set && !g_at[a].own && g_at[a].buffer == buffers[i]) g_at[a].set = false;
	}
}

static void gl32_s_glEnableVertexAttribArray(GLuint index) { if (index < 16) g_at[index].on = true; }
static void gl32_s_glDisableVertexAttribArray(GLuint index) { if (index < 16) g_at[index].on = false; }

static void prog_forget(GLuint program)
{
	int i;

	for (i = 0; i < 64; i++) if (g_prog[i].id == program) g_prog[i].known = false;
}

static void gl32_s_glUseProgram(GLuint program) { g_program = program; }
static void gl32_s_glLinkProgram(GLuint program) { prog_forget(program); }
/* The program in use stays the one in use: OpenGL ES keeps a deleted program until another is used */
static void gl32_s_glDeleteProgram(GLuint program) { prog_forget(program); }

/* Which arrays the program in use reads, one bit each: asked of the driver
 * once for a program, and again after it is linked anew */
static uint32_t program_reads(void)
{
	GLint n = 0, k;
	int   i;

	if (!g_program) return 0;
	for (i = 0; i < 64; i++) if (g_prog[i].known && g_prog[i].id == g_program) return g_prog[i].reads;
	i = g_prog_next++ & 63;
	g_prog[i].id = g_program;
	g_prog[i].reads = 0;
	glGetProgramiv(g_program, GL_ACTIVE_ATTRIBUTES, &n);
	for (k = 0; k < n && k < 64; k++) {
		char   name[256] = "";
		GLint  size = 0, at;
		GLenum type = 0;

		GLint  places, p;

		glGetActiveAttrib(g_program, (GLuint)k, sizeof name, NULL, &size, &type, name);
		at = name[0] ? glGetAttribLocation(g_program, name) : -1;
		/* A matrix takes one array for each of its columns */
		places = (type == 0x8B5A ? 2 : type == 0x8B5B ? 3 : type == 0x8B5C ? 4 : 1) * (size > 0 ? size : 1);
		for (p = 0; at >= 0 && p < places && at + p < 16; p++) g_prog[i].reads |= 1u << (at + p);
	}
	g_prog[i].known = true;
	return g_prog[i].reads;
}

/* Only what OpenGL ES 2.0 has goes to the driver: the two alignments. A
 * driver that knows more (row length, rows and pixels to skip: OpenGL ES 3)
 * would read or write at other places than the sizes checked here are for. */
static void gl32_g_glPixelStorei(GLenum pname, GLint param)
{
	if (pname != GL_UNPACK_ALIGNMENT && pname != GL_PACK_ALIGNMENT) { refuse(GL_INVALID_ENUM); return; }
	if (param != 1 && param != 2 && param != 4 && param != 8) { refuse(GL_INVALID_VALUE); return; }
	if (pname == GL_UNPACK_ALIGNMENT) gl32_unpack = (uint32_t)param;
	else gl32_pack = (uint32_t)param;
	glPixelStorei(pname, param);
}

/* Before a draw that uses `need` vertices. An enabled array with no pointer,
 * or with fewer vertices in its copy here than the draw uses, cannot be read.
 * A port may leave such an array enabled that its program does not read:
 * then it is turned off for this one draw (`off`, a bit each) and the draw
 * goes out as on any driver. When the program does read it, the draw is not
 * made, and the log says so once, with the array's number. */
static bool draw_prep(uint64_t need, uint32_t *off)
{
	static bool said;
	uint32_t reads = 0;
	bool asked = false;
	int  i;

	*off = 0;
	for (i = 0; i < 16; i++) {
		if (!g_at[i].on || (g_at[i].set && !(g_at[i].own && g_at[i].n < need))) continue;
		if (!asked) { reads = program_reads(); asked = true; }
		if (reads & (1u << i)) {
			if (!said)
				fprintf(stderr, "gl32-server: a draw was not made: array %d is enabled and the program reads it, and it has %s. "
				        "The picture may miss a part (said once)\n", i, g_at[i].set ? "fewer vertices than the draw uses" : "no vertices");
			said = true;
			refuse(GL_INVALID_OPERATION);
			return false;
		}
		*off |= 1u << i;
	}
	for (i = 0; i < 16; i++) if (*off & (1u << i)) glDisableVertexAttribArray((GLuint)i);
	return true;
}

static void draw_done(uint32_t off)
{
	int i;

	for (i = 0; i < 16; i++) if (off & (1u << i)) glEnableVertexAttribArray((GLuint)i);
}

/* An enabled array that the program reads has its vertices as a copy here */
static bool own_on(void)
{
	uint32_t reads = program_reads();
	int i;

	for (i = 0; i < 16; i++) if (g_at[i].on && g_at[i].own && (reads & (1u << i))) return true;
	return false;
}

static GLuint gl32ProgramReads(void) { return program_reads(); }

static uint32_t index_top(const unsigned char *at, GLsizei count, int one)
{
	uint32_t top = 0, v;
	GLsizei  i;

	for (i = 0; i < count; i++) {
		if (one == 1) v = at[i];
		else if (one == 2) { uint16_t w; memcpy(&w, at + 2 * (size_t)i, 2); v = w; }
		else memcpy(&v, at + 4 * (size_t)i, 4);
		if (v > top) top = v;
	}
	return top;
}

static void gl32_g_glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
	uint32_t off;

	/* OpenGL ES 2.0 leaves a negative first undefined: a driver may read before the vertices */
	if (first < 0) { refuse(GL_INVALID_VALUE); return; }
	if (count <= 0) { glDrawArrays(mode, first, count); return; }
	if (!draw_prep((uint64_t)first + (uint64_t)count, &off)) return;
	glDrawArrays(mode, first, count);
	draw_done(off);
}

static GLenum gl32GetError(void)
{
	GLenum e = g_error;

	if (e) { g_error = 0; return e; }
	return glGetError();
}

/* The extensions that need nothing from the forwarder: new formats and
 * modes only. One that adds a function or a pointer is not offered, since
 * the 32-bit side has no such function. */
static const char *const g_offered[] = {
	"GL_OES_texture_npot", "GL_OES_depth24", "GL_OES_depth_texture", "GL_OES_packed_depth_stencil", "GL_OES_rgb8_rgba8",
	"GL_OES_element_index_uint", "GL_OES_standard_derivatives", "GL_OES_compressed_ETC1_RGB8_texture",
	"GL_EXT_texture_format_BGRA8888", "GL_EXT_blend_minmax", "GL_OES_fbo_render_mipmap", "GL_OES_stencil8",
	"GL_EXT_texture_filter_anisotropic", "GL_IMG_texture_compression_pvrtc", "GL_OES_fragment_precision_high",
	"GL_EXT_shader_texture_lod", "GL_EXT_frag_depth", "GL_OES_texture_float", "GL_OES_texture_half_float",
	"GL_EXT_texture_rg", "GL_OES_vertex_half_float",
};

static GLint gl32GetString(GLenum name, GLsizei bufSize, GLchar *buf)
{
	const char *s = name == GL_VERSION || name == GL_SHADING_LANGUAGE_VERSION ? NULL : (const char *)glGetString(name);
	size_t at = 0;

	if (bufSize < 1) return -1;
	/* What the forwarder has, not what the driver behind it has: a port that
	 * reads "OpenGL ES 3.2" takes its OpenGL ES 3 way, whose functions are not
	 * in the 32-bit library */
	if (name == GL_VERSION || name == GL_SHADING_LANGUAGE_VERSION) {
		snprintf(buf, (size_t)bufSize, "%s", name == GL_VERSION ? "OpenGL ES 2.0 gl32" : "OpenGL ES GLSL ES 1.00");
		return (GLint)strlen(buf);
	}
	if (!s) return -1;
	if (name != GL_EXTENSIONS) {
		snprintf(buf, (size_t)bufSize, "%s", s);
		return (GLint)strlen(buf);
	}
	buf[0] = '\0';
	while (*s) {
		size_t k = strcspn(s, " "), i;

		for (i = 0; i < sizeof g_offered / sizeof g_offered[0]; i++)
			if (strlen(g_offered[i]) == k && !strncmp(g_offered[i], s, k) && at + k + 2 < (size_t)bufSize) {
				memcpy(buf + at, s, k);
				at += k;
				buf[at++] = ' ';
				buf[at] = '\0';
			}
		s += k;
		while (*s == ' ') s++;
	}
	return (GLint)at;
}

/* How many values, and what is answered here: no shader binary format is
 * offered, and no more compressed formats than one answer holds */
static int get_n(GLenum pname, GLint *fixed)
{
	GLint n = 0;

	*fixed = -1;
	/* OpenGL ES 3's own names for its version: none here */
	if (pname == 0x821B || pname == 0x821C || pname == 0x821D) { refuse(GL_INVALID_ENUM); *fixed = 0; return 0; }
	if (pname == GL_NUM_SHADER_BINARY_FORMATS || pname == GL_SHADER_BINARY_FORMATS) { *fixed = 0; return pname == GL_SHADER_BINARY_FORMATS ? 0 : 1; }
	if (pname == GL_NUM_COMPRESSED_TEXTURE_FORMATS || pname == GL_COMPRESSED_TEXTURE_FORMATS) {
		glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &n);
		if (n < 0) n = 0;
		if (n > GL32_GET_MAX) n = GL32_GET_MAX;
		if (pname == GL_NUM_COMPRESSED_TEXTURE_FORMATS) { *fixed = n; return 1; }
		return n;
	}
	return gl32_get_n(pname);
}

static GLint gl32GetIntegerv(GLenum pname, GLint *data)
{
	GLint fixed, n = get_n(pname, &fixed), big[512] = { 0 };

	if (fixed >= 0) { data[0] = fixed; return n; }
	if (pname == GL_COMPRESSED_TEXTURE_FORMATS) {
		/* The driver may have more than one answer holds: into a larger place first */
		GLint all = 0;

		glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &all);
		if (all < 0 || all > 512) return 0;
		glGetIntegerv(pname, big);
		memcpy(data, big, (size_t)n * 4);
		return n;
	}
	glGetIntegerv(pname, data);
	return n;
}

static GLint gl32GetFloatv(GLenum pname, GLfloat *data)
{
	GLint fixed, n = get_n(pname, &fixed), ints[GL32_GET_MAX] = { 0 }, i;

	if (fixed >= 0 || pname == GL_COMPRESSED_TEXTURE_FORMATS) {
		n = gl32GetIntegerv(pname, ints);
		for (i = 0; i < n; i++) data[i] = (GLfloat)ints[i];
		return n;
	}
	glGetFloatv(pname, data);
	return n;
}

static GLint gl32GetBooleanv(GLenum pname, GLboolean *data)
{
	GLint fixed, n = get_n(pname, &fixed), ints[GL32_GET_MAX] = { 0 }, i;

	if (fixed >= 0 || pname == GL_COMPRESSED_TEXTURE_FORMATS) {
		n = gl32GetIntegerv(pname, ints);
		for (i = 0; i < n; i++) data[i] = ints[i] != 0;
		return n;
	}
	glGetBooleanv(pname, data);
	return n;
}

/* A uniform's value has 1 to 16 parts, and GL does not say how many it
 * wrote. Asked twice over two different fillings: what is the same in both
 * was written. */
static GLint gl32GetUniformfv(GLuint program, GLint location, GLfloat *params)
{
	uint32_t a[16], b[16];
	int i, n = 0;

	for (i = 0; i < 16; i++) { a[i] = 0x7fc0a5a5u + (uint32_t)i; b[i] = 0x7fc05a5au - (uint32_t)i; }
	glGetUniformfv(program, location, (GLfloat *)(void *)a);
	glGetUniformfv(program, location, (GLfloat *)(void *)b);
	while (n < 16 && a[n] == b[n]) n++;
	memcpy(params, a, (size_t)n * 4);
	return n;
}

static GLint gl32GetUniformiv(GLuint program, GLint location, GLint *params)
{
	uint32_t a[16], b[16];
	int i, n = 0;

	for (i = 0; i < 16; i++) { a[i] = 0x5a5a0000u + (uint32_t)i; b[i] = 0xa5a50000u - (uint32_t)i; }
	glGetUniformiv(program, location, (GLint *)(void *)a);
	glGetUniformiv(program, location, (GLint *)(void *)b);
	while (n < 16 && a[n] == b[n]) n++;
	memcpy(params, a, (size_t)n * 4);
	return n;
}

static void gl32ShaderSource(GLuint shader, const GLchar *source)
{
	glShaderSource(shader, 1, &source, NULL);
}

/* A vertex type the driver takes: OpenGL ES 2.0's, and half floats where the driver lists them */
static bool vertex_type(GLenum type)
{
	static int half = -1;

	if (type != 0x8D61) return gl32_type_size(type) > 0;
	if (half < 0) {
		const char *ext = (const char *)glGetString(GL_EXTENSIONS);

		half = ext && strstr(ext, "GL_OES_vertex_half_float") != NULL;
	}
	return half == 1;
}

static void gl32VertexAttribOffset(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, GLuint offset)
{
	/* With no array buffer bound the number would be a plain address for the driver */
	if (!g_array) { refuse(GL_INVALID_OPERATION); return; }
	/* What the driver would refuse, refused here first: it keeps its old
	 * pointer then, and the note that the array has a buffer's offset would be untrue */
	if (index >= 16 || size < 1 || size > 4 || stride < 0 || !vertex_type(type)) { refuse(GL_INVALID_VALUE); return; }
	g_at[index].set = true;
	g_at[index].own = false;
	g_at[index].buffer = g_array;
	glVertexAttribPointer(index, size, type, normalized, stride, (const void *)(uintptr_t)offset);
}

static void gl32AttribNone(GLuint index)
{
	if (index >= 16) return;
	/* No vertices: the pointer the driver has from before is not to be read */
	g_at[index].set = false;
	g_at[index].own = false;
	g_at[index].n = 0;
}

/* Vertices from the port's own memory, side by side. They must stay until
 * the draw, so they are copied out of the ring. */
static void gl32AttribData(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei count, const void *data)
{
	size_t n;
	void  *copy;

	/* Until the new vertices are in, this array has none: after a refusal
	 * below, the next draw must not use those of an earlier one */
	if (index < 16) g_at[index].set = false;
	if (index >= 16 || size < 1 || size > 4 || count < 1 || !vertex_type(type)) { refuse(GL_INVALID_VALUE); return; }
	n = (size_t)count * (size_t)size * (size_t)gl32_type_size(type);
	/* A new block first: the driver has the old one's address until the call below */
	if (!(copy = malloc(n))) { refuse(GL_OUT_OF_MEMORY); return; }
	memcpy(copy, data, n);
	if (g_array) glBindBuffer(GL_ARRAY_BUFFER, 0);
	glVertexAttribPointer(index, size, type, normalized, 0, copy);
	if (g_array) glBindBuffer(GL_ARRAY_BUFFER, g_array);
	free(g_at[index].data);
	g_at[index].data = copy;
	g_at[index].set = g_at[index].own = true;
	g_at[index].n = (uint32_t)count;
}

/* Indices from the port's own memory. Copied out first: the largest one is
 * found on the same bytes that the driver then reads. */
static void gl32DrawElementsData(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
	uint32_t off;
	int    one = gl32_index_size(type);
	void  *own;

	/* With an index buffer bound the pointer would be an offset into it */
	if (g_element) { refuse(GL_INVALID_OPERATION); return; }
	if (count <= 0 || one < 1) { glDrawElements(mode, count, type, NULL); return; }
	if (!(own = malloc((size_t)count * (size_t)one))) { refuse(GL_OUT_OF_MEMORY); return; }
	memcpy(own, indices, (size_t)count * (size_t)one);
	if (draw_prep((uint64_t)index_top(own, count, one) + 1, &off)) {
		glDrawElements(mode, count, type, own);
		draw_done(off);
	}
	free(own);
}

/* Indices from the bound index buffer. When the vertices are copies here,
 * the largest index comes from this program's own copy of that buffer; with
 * no such copy (a buffer filled as an array buffer) the draw is not made. */
static void gl32DrawElementsOffset(GLenum mode, GLsizei count, GLenum type, GLuint offset)
{
	uint32_t off = 0;
	int one = gl32_index_size(type);

	if (!g_element) { refuse(GL_INVALID_OPERATION); return; }
	if (count > 0 && one > 0) {
		uint64_t need = 0;

		if (own_on()) {
			struct shadow *sh = shadow_of(g_element, false);

			if (!sh || (uint64_t)offset + (uint64_t)count * (uint64_t)one > sh->n) {
				static bool said;

				if (!said)
					fprintf(stderr, "gl32-server: a draw was not made: its vertices are in the port's memory and its indices in a buffer "
					        "whose bytes are not known here (filled as an array buffer). The picture may miss a part (said once)\n");
				said = true;
				refuse(GL_INVALID_OPERATION);
				return;
			}
			need = (uint64_t)index_top(sh->data + offset, count, one) + 1;
		}
		if (!draw_prep(need, &off)) return;
	}
	glDrawElements(mode, count, type, (const void *)(uintptr_t)offset);
	draw_done(off);
}

static void gl32Swap(void)
{
	gl32_win_swap();
	g_frames++;
}

static GLint gl32WinOpen(GLint *size)
{
	int w = 0, h = 0;

	if (!gl32_win_open(&w, &h)) return 0;
	size[0] = w;
	size[1] = h;
	return 1;
}

static void gl32WinInterval(GLint interval) { gl32_win_interval(interval); }

/* A port's next context starts as a new one does */
static void gl32WinReset(void)
{
	int i;

	gl32_win_reset();
	for (i = 0; i < 16; i++) free(g_at[i].data);
	memset(g_at, 0, sizeof g_at);
	for (i = 0; i < g_shadows; i++) free(g_shadow[i].data);
	g_shadows = 0;
	g_array = g_element = 0;
	g_program = 0;
	memset(g_prog, 0, sizeof g_prog);
	gl32_unpack = gl32_pack = 4;
	g_error = 0;
}
