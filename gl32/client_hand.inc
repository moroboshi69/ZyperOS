/* What the 32-bit side must remember: a pointer to vertices in the port's
 * own memory means nothing to the server, so the vertices themselves go, at
 * the draw that uses them. This part comes before the made functions. */

#define GL32_ATTRIBS 16
static struct {
	bool  on, ours;       /* enabled; its pointer is the port's memory, not a buffer's offset */
	GLint size;
	GLenum type;
	GLboolean normalized;
	GLsizei stride;
	const void *pointer;
} g_attrib[GL32_ATTRIBS];
static GLuint g_array, g_element;   /* the buffers bound now */

/* The index buffers' bytes, kept here too: a draw with the port's own
 * vertices must know the largest index it uses */
static struct shadow { GLuint id; size_t n; unsigned char *data; } *g_shadow;
static int g_shadows;

static struct shadow *shadow_of(GLuint id, bool make)
{
	int i;

	for (i = 0; i < g_shadows; i++) if (g_shadow[i].id == id) return &g_shadow[i];
	if (!make || !(g_shadow = realloc(g_shadow, (size_t)(g_shadows + 1) * sizeof *g_shadow))) return NULL;
	g_shadow[g_shadows] = (struct shadow){ id, 0, NULL };
	return &g_shadow[g_shadows++];
}

static void gl32_c_glBindBuffer(GLenum target, GLuint buffer)
{
	if (target == 0x8892) g_array = buffer;          /* ARRAY_BUFFER */
	else if (target == 0x8893) g_element = buffer;   /* ELEMENT_ARRAY_BUFFER */
}

static void gl32_c_glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
	struct shadow *s;

	(void)usage;
	/* Written as an array buffer: what it holds as indices is not known here any more */
	if (target == 0x8892 && g_array && (s = shadow_of(g_array, false))) { free(s->data); *s = g_shadow[--g_shadows]; }
	if (target != 0x8893 || !g_element || size < 0 || !(s = shadow_of(g_element, true))) return;
	free(s->data);
	s->n = 0;
	if (!(s->data = calloc(1, (size_t)size + 1))) return;
	s->n = (size_t)size;
	if (data) memcpy(s->data, data, s->n);
}

static void gl32_c_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
	struct shadow *s;

	if (target == 0x8892 && g_array && (s = shadow_of(g_array, false))) { free(s->data); *s = g_shadow[--g_shadows]; }
	if (target != 0x8893 || !g_element || !(s = shadow_of(g_element, false))) return;
	if (offset < 0 || size < 0 || !data || (size_t)offset + (size_t)size > s->n) return;
	memcpy(s->data + offset, data, (size_t)size);
}

static void gl32_c_glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
	int i;

	for (i = 0; buffers && i < n; i++) {
		struct shadow *s = shadow_of(buffers[i], false);

		if (s) { free(s->data); *s = g_shadow[--g_shadows]; }
		if (buffers[i] && buffers[i] == g_array) g_array = 0;
		if (buffers[i] && buffers[i] == g_element) g_element = 0;
	}
}

static void gl32_c_glPixelStorei(GLenum pname, GLint param)
{
	if (param != 1 && param != 2 && param != 4 && param != 8) return;
	if (pname == 0x0CF5) gl32_unpack = (uint32_t)param;      /* UNPACK_ALIGNMENT */
	else if (pname == 0x0D05) gl32_pack = (uint32_t)param;   /* PACK_ALIGNMENT */
}

/* The program in use, and for the last few programs which arrays they read
 * (asked of the server once for each, client_own.inc) */
static GLuint g_cprogram;
/* A miss is a waiting call, so more than a port with many shaders has in use at a time */
#define GL32_PROGRAMS 64
static struct { GLuint id; uint32_t reads; bool known; } g_cprog[GL32_PROGRAMS];
static int g_cprog_next;

static void cprog_forget(GLuint program)
{
	int i;

	for (i = 0; i < GL32_PROGRAMS; i++) if (g_cprog[i].id == program) g_cprog[i].known = false;
}

static void gl32_c_glUseProgram(GLuint program) { g_cprogram = program; }
static void gl32_c_glLinkProgram(GLuint program) { cprog_forget(program); }
static void gl32_c_glDeleteProgram(GLuint program) { cprog_forget(program); }

/* A new context: nothing of the old one's is bound, enabled or kept */
static void gl32_forget(void)
{
	int i;

	g_cprogram = 0;
	memset(g_cprog, 0, sizeof g_cprog);

	for (i = 0; i < g_shadows; i++) free(g_shadow[i].data);
	g_shadows = 0;
	memset(g_attrib, 0, sizeof g_attrib);
	g_array = g_element = 0;
	gl32_unpack = gl32_pack = 4;
}

static void gl32_c_glEnableVertexAttribArray(GLuint index) { if (index < GL32_ATTRIBS) g_attrib[index].on = true; }
static void gl32_c_glDisableVertexAttribArray(GLuint index) { if (index < GL32_ATTRIBS) g_attrib[index].on = false; }
