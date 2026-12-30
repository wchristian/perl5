/*    tokdump.c
 *
 *    Copyright (C) 2026 by Larry Wall and others
 *
 *    You may distribute under the terms of either the GNU General Public
 *    License or the Artistic License, as specified in the README file.
 *
 */

/* This file writes down which tokens perl finds in the source files it
 * compiles, when the environment variable PERL_DUMP_TOKENS names a file to
 * write to. perltokens.pod documents the output.
 *
 * The output uses kinds of token that are defined in terms of the language,
 * not perl's own token codes, so that the lexer can change without breaking
 * the programs that read it. S_kind_of_token() translates between the two. A
 * change to the token codes in perly.y normally only needs a change there.
 *
 * What a piece of text is comes from two places:
 *
 *  - Most tokens are what yyl_try() returns. yylex() calls
 *    token_dump_begin() before it and token_dump_end() after it. The text in
 *    between is the text of the token.
 *
 *  - yyl_try() also reads things that never become a token of their own,
 *    such as comments, or several things at once, such as the name after
 *    "sub". The places in toke.c that read these call token_dump_claim(),
 *    and token_dump_end() leaves out what has been claimed that way.
 *
 * Claims are kept until perl is done with the file. They are then sorted and
 * written in one go, because a "use" makes perl compile another file in the
 * middle of the current one.
 */

#include "EXTERN.h"
#define PERL_IN_TOKDUMP_C
#include "perl.h"
#include "tokdump.h"

#define TOKEN_DUMP_VERSION "1"

/* As in toke.c. */
#define PL_linestr      (PL_parser->linestr)
#define PL_bufptr       (PL_parser->bufptr)

#ifdef WIN32
/* PerlLIO_flock() needs this when it isn't a function of PL_LIO. */
#  define FLOCK flock
#endif

/* In the order of token_dump_kind. */
static const char * const S_kind_names[] = {
    "",
    "attribute",
    "attribute-arguments",
    "bareword",
    "bom",
    "builtin",
    "command",
    "comment",
    "content",
    "end-marker",
    "filehandle",
    "format-line",
    "format-name",
    "function",
    "glob",
    "heredoc",
    "heredoc-end",
    "heredoc-text",
    "keyword",
    "label",
    "match",
    "method",
    "modifiers",
    "number",
    "operator",
    "package",
    "plugin",
    "pod",
    "prototype",
    "punctuation",
    "quote-operator",
    "quoted-word",
    "readline",
    "regex",
    "replacement",
    "string",
    "sub-name",
    "substitution",
    "transliteration",
    "unknown",
    "variable",
    "version",
    "word-list",
};
STATIC_ASSERT_DECL(C_ARRAY_LENGTH(S_kind_names) == TD_KIND_COUNT);

/* Reads PERL_DUMP_TOKENS and opens the file. perl_parse() calls this once,
 * after it has processed the command line switches. */
void
Perl_token_dump_open(pTHX)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_OPEN;

    const char *file;

    /* Like PERLIO_DEBUG, this must not let the user of a privileged script
     * choose a file to write to. */
    if (   TAINTING_get
        || PerlProc_getuid() != PerlProc_geteuid()
        || PerlProc_getgid() != PerlProc_getegid())
    {
        return;
    }

    file = PerlEnv_getenv("PERL_DUMP_TOKENS");
    if (!file || !*file)
        return;

    /* Append, because perls started by this one write to the same file. */
    PL_token_dump_fd = PerlLIO_open3_cloexec(file,
                                    O_WRONLY | O_CREAT | O_APPEND | O_BINARY,
                                    0666);
    if (PL_token_dump_fd < 0)
        warn("Can't open PERL_DUMP_TOKENS file \"%s\": %s",
             file, Strerror(errno));
}

/* The level that belongs to a buffer, or NULL. */
static token_dump_level *
S_level_of(yy_token_dump *dump, const SV *linestr)
{
    I32 i;
    for (i = dump->level_count - 1; i >= 0; i--) {
        if (dump->levels[i].linestr == linestr)
            return &dump->levels[i];
    }
    return NULL;
}

/* The level that is being lexed. This drops the levels of quotes that have
 * ended since the last call. sublex_done() isn't the place for that, because
 * an exception can also end a quote. It returns NULL while scan_heredoc()
 * reads lines into a buffer of its own. */
static token_dump_level *
S_current_level(pTHX_ yy_token_dump *dump)
{
    token_dump_level * const level = S_level_of(dump, PL_linestr);
    if (level) {
        while (&dump->levels[dump->level_count - 1] != level)
            Safefree(dump->levels[--dump->level_count].offsets);
    }
    return level;
}

/* The current level if its offsets fit the buffer, or NULL. They don't if a
 * module has changed the buffer without telling perl, or if a quote's contents
 * weren't found in the source. The next line from the file has some again. */
static token_dump_level *
S_usable_level(pTHX_ yy_token_dump *dump)
{
    token_dump_level * const level = S_current_level(aTHX_ dump);
    return level && level->count == SvCUR(PL_linestr) ? level : NULL;
}

static void
S_grow_offsets(pTHX_ token_dump_level *level, STRLEN count)
{
    if (count > level->allocated) {
        level->allocated = count + count / 2 + 80;
        Renew(level->offsets, level->allocated, STRLEN);
    }
}

/* Sets the offsets of count bytes from index on. They are consecutive ones
 * from offset on, or TD_NOWHERE. */
static void
S_set_offsets(pTHX_ token_dump_level *level, STRLEN index, STRLEN count,
                    STRLEN offset)
{
    STRLEN i;
    S_grow_offsets(aTHX_ level, index + count);

    for (i = level->count; i < index; i++)
        level->offsets[i] = TD_NOWHERE;
    for (i = 0; i < count; i++)
        level->offsets[index + i] = offset == TD_NOWHERE ? offset : offset + i;
    level->count = index + count;
}

static token_dump_level *
S_new_level(pTHX_ yy_token_dump *dump, const SV *linestr)
{
    token_dump_level *level;

    if (dump->level_count == dump->levels_allocated) {
        dump->levels_allocated += 8;
        Renew(dump->levels, dump->levels_allocated, token_dump_level);
    }
    level = &dump->levels[dump->level_count++];
    Zero(level, 1, token_dump_level);
    level->linestr = linestr;
    return level;
}

/* lex_start() calls this for every file. */
void
Perl_token_dump_start(pTHX_ yy_parser *parser)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_START;

    yy_token_dump *dump;
    const char * const file = CopFILE(&PL_compiling);
    const STRLEN len = SvCUR(parser->linestr);

    Newxz(dump, 1, yy_token_dump);
    dump->file = newSVpv(file ? file : "", 0);
    dump->source = newSVpvs("");
    dump->limit = dump->pod_start = TD_NOWHERE;
    dump->pid = PerlProc_getpid();
    parser->token_dump = dump;

    S_new_level(aTHX_ dump, parser->linestr);

    /* With -x, perl.c has already read the #! line, and has put a newline back
     * that the lexer reads next. Otherwise the buffer is empty or only holds a
     * newline that isn't from the file. */
    if (len > 1) {
        dump->skip_newline = TRUE;
        sv_catsv_nomg(dump->source, parser->linestr);
        S_set_offsets(aTHX_ &dump->levels[0], 0, len, 0);
    }
    else
        S_set_offsets(aTHX_ &dump->levels[0], 0, len, TD_NOWHERE);
}

/* -x has skipped this many lines before the program. */
void
Perl_token_dump_skip_lines(pTHX_ line_t lines)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_SKIP_LINES;

    if (TOKEN_DUMP_ON)
        PL_parser->token_dump->skipped_lines = lines;
}

/* The number of the line, counted from 0, that holds an offset. */
static STRLEN
S_line_of(const STRLEN *line_starts, STRLEN line_count, STRLEN offset)
{
    STRLEN low = 0;
    STRLEN high = line_count;
    while (high - low > 1) {
        const STRLEN middle = low + (high - low) / 2;
        if (line_starts[middle] <= offset)
            low = middle;
        else
            high = middle;
    }
    return low;
}

static STRLEN
S_count_lines(const char *text, STRLEN len)
{
    STRLEN lines = 0;
    const char * const end = text + len;
    while ((text = (const char *) memchr(text, '\n', end - text))) {
        lines++;
        text++;
    }
    return lines;
}

/* Whether other tokens can be inside of one of this kind, and fill it. */
static bool
S_is_quoted_text(token_dump_kind kind)
{
    return kind == TD_CONTENT || kind == TD_REPLACEMENT
        || kind == TD_HEREDOC_TEXT;
}

/* Sorts by position, with a claim before those it contains. */
static int
S_compare_claims(const void *a, const void *b)
{
    const token_dump_claim_t * const x = (const token_dump_claim_t *) a;
    const token_dump_claim_t * const y = (const token_dump_claim_t *) b;

    if (x->range.start != y->range.start)
        return x->range.start < y->range.start ? -1 : 1;
    if (x->range.end != y->range.end)
        return x->range.end > y->range.end ? -1 : 1;
    if (S_is_quoted_text(x->kind) != S_is_quoted_text(y->kind))
        return S_is_quoted_text(x->kind) ? -1 : 1;
    return x->order < y->order ? -1 : x->order > y->order;
}

/* Records what a piece of text is. */
void
Perl_token_dump_claim(pTHX_ U8 kind, STRLEN start, STRLEN end)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_CLAIM;

    yy_token_dump * const dump = PL_parser->token_dump;
    const char * const source = SvPVX_const(dump->source);
    token_dump_claim_t *claim;

    if (start == TD_NOWHERE || end == TD_NOWHERE)
        return;

    /* The lexer sees these as whole lines, but the line end isn't part of
     * them. */
    if (kind == TD_COMMENT || kind == TD_FORMAT_LINE || kind == TD_POD) {
        while (end > start && (source[end - 1] == '\n' || source[end - 1] == '\r'))
            end--;
    }

    /* The empty parts of a quote are tokens, too, because they show where its
     * delimiters are. */
    if (   start > end
        || (start == end && kind != TD_CONTENT && kind != TD_REPLACEMENT))
    {
        return;
    }

    if (dump->claim_count == dump->claims_allocated) {
        dump->claims_allocated += dump->claims_allocated / 2 + 256;
        Renew(dump->claims, dump->claims_allocated, token_dump_claim_t);
    }
    claim = &dump->claims[dump->claim_count];
    claim->range.start = start;
    claim->range.end = end;
    claim->order = dump->claim_count++;
    claim->kind = (token_dump_kind) kind;

    if (kind == TD_END_MARKER && dump->level_count == 1)
        dump->limit = end;
}

/* Sorts the claims and removes those that a later one replaces. The lexer
 * often looks ahead and then reads the same text again, so the later claim is
 * the one that counts. After this, claims either contain each other or don't
 * overlap at all. */
static void
S_tidy_claims(pTHX_ yy_token_dump *dump)
{
    token_dump_claim_t * const claims = dump->claims;
    STRLEN *open;               /* the claims that contain the current one */
    STRLEN open_count = 0;
    STRLEN i, kept = 0;

    if (!dump->claim_count)
        return;

    qsort(claims, dump->claim_count, sizeof(*claims), S_compare_claims);
    Newx(open, dump->claim_count, STRLEN);

    for (i = 0; i < dump->claim_count; i++) {
        const token_dump_range range = claims[i].range;
        bool keep = TRUE;

        if (   i + 1 < dump->claim_count
            && claims[i + 1].range.start == range.start
            && claims[i + 1].range.end == range.end
            && S_is_quoted_text(claims[i + 1].kind)
                   == S_is_quoted_text(claims[i].kind))
        {
            continue;
        }

        while (open_count
               && claims[open[open_count - 1]].range.end <= range.start)
            open_count--;

        while (open_count && claims[open[open_count - 1]].range.end < range.end) {
            token_dump_claim_t * const other = &claims[open[open_count - 1]];
            if (other->order > claims[i].order) {
                keep = FALSE;
                break;
            }
            other->kind = TD_NONE;
            open_count--;
        }

        if (keep) {
            claims[kept] = claims[i];
            open[open_count++] = kept++;
        }
    }

    Safefree(open);
    dump->claim_count = kept;
}

static void
S_print_token(pTHX_ SV *out, token_dump_kind kind, token_dump_range range,
                    const STRLEN *line_starts, STRLEN line_count,
                    line_t skipped_lines)
{
    const STRLEN first = S_line_of(line_starts, line_count, range.start);
    /* The end is the position after the last byte. That byte's line is the
     * one to use, or a token that ends with a newline would end on the next
     * line. */
    const STRLEN last = range.end > range.start
        ? S_line_of(line_starts, line_count, range.end - 1) : first;

    sv_catpvf(out, "%s\t%" UVuf "\t%" UVuf "\t%" UVuf "\t%" UVuf "\n",
              S_kind_names[kind],
              (UV) first + 1 + skipped_lines,
              (UV) (range.start - line_starts[first]),
              (UV) last + 1 + skipped_lines,
              (UV) (range.end - line_starts[last]));
}

/* Prints the text between two tokens that nothing has claimed, if there is
 * any besides whitespace. */
static void
S_print_unknown(pTHX_ SV *out, const char *source, token_dump_range gap,
                      const STRLEN *line_starts, STRLEN line_count,
                      line_t skipped_lines)
{
    while (gap.start < gap.end && isSPACE(source[gap.start]))
        gap.start++;
    while (gap.end > gap.start && isSPACE(source[gap.end - 1]))
        gap.end--;
    if (gap.start < gap.end)
        S_print_token(aTHX_ out, TD_UNKNOWN, gap, line_starts, line_count,
                            skipped_lines);
}

/* A file name can contain the characters that separate fields and lines. */
static void
S_print_file_name(pTHX_ SV *out, SV *file)
{
    const char *s = SvPVX_const(file);
    const char * const end = SvEND(file);
    for (; s < end; s++) {
        switch (*s) {
        case '\\': sv_catpvs(out, "\\\\");  break;
        case '\t': sv_catpvs(out, "\\t");   break;
        case '\n': sv_catpvs(out, "\\n");   break;
        default:   sv_catpvn(out, s, 1);
        }
    }
}

static void
S_write_dump(pTHX_ yy_token_dump *dump, bool has_errors)
{
    SV * const out = newSVpvs("");
    const char * const source = SvPVX_const(dump->source);
    const STRLEN len = SvCUR(dump->source);
    const STRLEN line_count = S_count_lines(source, len) + 1;
    STRLEN *line_starts;
    token_dump_range gap = { 0, 0 };
    STRLEN i, line = 0;
    const char *text;
    STRLEN left;

    Newx(line_starts, line_count, STRLEN);
    line_starts[line++] = 0;
    for (i = 0; i < len; i++) {
        if (source[i] == '\n')
            line_starts[line++] = i + 1;
    }

    sv_catpvs(out, "%perl-tokens\t" TOKEN_DUMP_VERSION "\n%file\t");
    S_print_file_name(aTHX_ out, dump->file);
    sv_catpvs(out, "\n");
    if (dump->filtered_from)
        sv_catpvf(out, "%%filtered\t%" LINE_Tf "\n",
                  dump->filtered_from + dump->skipped_lines);

    for (i = 0; i < dump->claim_count; i++) {
        const token_dump_claim_t * const claim = &dump->claims[i];
        if (claim->kind == TD_NONE || claim->range.start >= dump->limit)
            continue;

        gap.end = claim->range.start;
        S_print_unknown(aTHX_ out, source, gap, line_starts, line_count,
                              dump->skipped_lines);
        S_print_token(aTHX_ out, claim->kind, claim->range,
                            line_starts, line_count, dump->skipped_lines);
        gap.start = MAX(gap.start, claim->range.end);
    }

    gap.end = MIN(dump->complete ? len : dump->consumed, dump->limit);
    S_print_unknown(aTHX_ out, source, gap, line_starts, line_count,
                          dump->skipped_lines);

    if (!dump->complete)
        sv_catpvs(out, "%end\tincomplete\n");
    else if (has_errors)
        sv_catpvs(out, "%end\terrors\n");
    else
        sv_catpvs(out, "%end\tcomplete\n");

    text = SvPVX_const(out);
    left = SvCUR(out);
#ifdef WIN32
    /* O_APPEND only moves to the end of the file before each write there, so
     * two perls could write to the same place. */
    PerlLIO_flock(PL_token_dump_fd, LOCK_EX);
#endif
    while (left) {
        const SSize_t written = PerlLIO_write(PL_token_dump_fd, text, left);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            break;
        text += written;
        left -= written;
    }
#ifdef WIN32
    PerlLIO_flock(PL_token_dump_fd, LOCK_UN);
#endif

    Safefree(line_starts);
    SvREFCNT_dec_NN(out);
}

/* Writes the tokens of a file, and frees the dump. parser_free() calls this,
 * also when an exception ends the compilation. */
void
Perl_token_dump_finish(pTHX_ yy_token_dump *dump, U8 error_count)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_FINISH;

    dSAVE_ERRNO;

    /* A process forked by a BEGIN block has a copy of the parser, too, but
     * the file is its parent's. */
    if (dump->pid == PerlProc_getpid() && PL_token_dump_fd >= 0) {
        S_tidy_claims(aTHX_ dump);
        S_write_dump(aTHX_ dump, cBOOL(error_count));
    }

    while (dump->level_count)
        Safefree(dump->levels[--dump->level_count].offsets);
    Safefree(dump->levels);
    Safefree(dump->heredocs);
    Safefree(dump->claims);
    SvREFCNT_dec_NN(dump->source);
    SvREFCNT_dec_NN(dump->file);
    Safefree(dump);

    RESTORE_ERRNO;
}

/* lex_next_chunk() has appended text to the buffer, from index on. It is
 * either the next text from the file, or something that perl has made up to
 * end the program. */
void
Perl_token_dump_chunk(pTHX_ STRLEN index, bool from_file)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_CHUNK;

    yy_token_dump * const dump = PL_parser->token_dump;
    const STRLEN len = SvCUR(PL_linestr) - index;
    const STRLEN offset = SvCUR(dump->source);
    token_dump_level * const level = S_current_level(aTHX_ dump);

    if (dump->skip_newline) {
        dump->skip_newline = FALSE;
        from_file = FALSE;
    }

    if (from_file) {
        dump->last_chunk = offset;
        sv_catpvn_nomg(dump->source, SvPVX_const(PL_linestr) + index, len);
    }
    else
        token_dump_end_pod();

    if (level) {
        if (level->count != index)
            level->count = 0;
        S_set_offsets(aTHX_ level, index, len, from_file ? offset : TD_NOWHERE);
    }
}

/* The buffer now only holds text that isn't from the file. */
void
Perl_token_dump_generated(pTHX)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_GENERATED;

    token_dump_level * const level
        = S_current_level(aTHX_ PL_parser->token_dump);
    if (level) {
        level->count = 0;
        S_set_offsets(aTHX_ level, 0, SvCUR(PL_linestr), TD_NOWHERE);
    }
}

/* A module has inserted text into the buffer. */
void
Perl_token_dump_insert(pTHX_ STRLEN index, STRLEN len)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_INSERT;

    token_dump_level * const level
        = S_current_level(aTHX_ PL_parser->token_dump);
    STRLEN i;

    if (!level || index > level->count)
        return;

    S_grow_offsets(aTHX_ level, level->count + len);
    Move(level->offsets + index, level->offsets + index + len,
         level->count - index, STRLEN);
    for (i = 0; i < len; i++)
        level->offsets[index + i] = TD_NOWHERE;
    level->count += len;
}

/* Text has been removed from a buffer, which isn't always the current one. */
void
Perl_token_dump_cut(pTHX_ const SV *linestr, STRLEN index, STRLEN len)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_CUT;

    token_dump_level * const level
        = S_level_of(PL_parser->token_dump, linestr);

    if (!level || index + len > level->count)
        return;

    Move(level->offsets + index + len, level->offsets + index,
         level->count - index - len, STRLEN);
    level->count -= len;
}

/* A source filter gets the text that follows. decoded means that it is
 * perl's own filter for UTF-16, which has already replaced the first line. */
void
Perl_token_dump_filter(pTHX_ bool decoded)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_FILTER;

    yy_token_dump * const dump = PL_parser->token_dump;

    if (decoded) {
        sv_setpvn(dump->source, SvPVX_const(PL_linestr), SvCUR(PL_linestr));
        dump->levels[0].count = 0;
        S_set_offsets(aTHX_ &dump->levels[0], 0, SvCUR(PL_linestr), 0);
        dump->filtered_from = 1;
    }
    /* perl.c adds a filter to read the program from -e before it has read
     * anything. That one doesn't change anything. */
    else if (!dump->filtered_from && (SvCUR(dump->source) || PL_in_eval)) {
        dump->filtered_from = 1 + (line_t) S_count_lines(
                        SvPVX_const(dump->source), SvCUR(dump->source));
    }
}

/* Where the byte at p is in the source, or TD_NOWHERE if it isn't from
 * there. */
STRLEN
Perl_token_dump_pos(pTHX_ const char *p)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_POS;

    yy_token_dump * const dump = PL_parser->token_dump;
    const token_dump_level * const level = S_usable_level(aTHX_ dump);
    STRLEN index, offset;

    if (!level || p < SvPVX_const(PL_linestr))
        return TD_NOWHERE;
    index = p - SvPVX_const(PL_linestr);
    if (index >= level->count)
        return TD_NOWHERE;

    /* A module could have changed the buffer without changing its length. */
    offset = level->offsets[index];
    if (offset != TD_NOWHERE && SvPVX_const(dump->source)[offset] != *p)
        return TD_NOWHERE;
    return offset;
}

/* Where the text before p ends in the source. This differs from the position
 * of p if the source has something in between that isn't in the buffer, such
 * as the backslash before an escaped delimiter. */
STRLEN
Perl_token_dump_boundary(pTHX_ const char *p)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_BOUNDARY;

    const token_dump_level * const level
        = S_usable_level(aTHX_ PL_parser->token_dump);
    STRLEN index;

    if (!level || p < SvPVX_const(PL_linestr))
        return TD_NOWHERE;

    for (index = MIN((STRLEN) (p - SvPVX_const(PL_linestr)), level->count);
         index > 0;
         index--)
    {
        if (level->offsets[index - 1] != TD_NOWHERE)
            return level->offsets[index - 1] + 1;
    }
    return level->count ? level->offsets[0] : TD_NOWHERE;
}

/* If a heredoc is at offset, this returns where it and those directly after
 * it end. It only looks at heredocs that start after the offset outer, because
 * the others are around the text that the caller looks at, or are that text. */
static STRLEN
S_skip_heredocs(const yy_token_dump *dump, STRLEN offset, STRLEN outer)
{
    const token_dump_range * const heredocs = dump->heredocs;
    STRLEN i = dump->heredoc_count;

    while (i-- && heredocs[i].end > offset) {
        if (heredocs[i].start <= offset && heredocs[i].start > outer) {
            offset = heredocs[i].end;
            while (++i < dump->heredoc_count && heredocs[i].start <= offset)
                offset = MAX(offset, heredocs[i].end);
            break;
        }
    }
    return offset;
}

/* Sets the offsets for the contents of a quote, which are the bytes of
 * linestr from index on, without the last tail bytes. They are a copy of the
 * range of the source, except for these differences:
 * - The backslash before a delimiter, the indentation of a <<~ heredoc and the
 *   CR of a CRLF are missing.
 * - A CR without LF has become an LF.
 * - If a heredoc starts on the line where the quote starts, its text is in the
 *   middle of the quote in the source, and is missing. */
static void
S_match_contents(pTHX_ yy_token_dump *dump, token_dump_level *level,
                       SV *linestr, STRLEN index, STRLEN tail,
                       token_dump_range range)
{
    const char * const source = SvPVX_const(dump->source);
    const char * const copy = SvPVX_const(linestr);
    const STRLEN len = SvCUR(linestr);
    STRLEN offset = range.start;
    STRLEN i;

    level->linestr = linestr;
    level->count = 0;
    S_set_offsets(aTHX_ level, 0, len, TD_NOWHERE);
    if (range.start == TD_NOWHERE || range.end == TD_NOWHERE) {
        level->count = 0;
        return;
    }

    for (i = index; i + tail < len; i++) {
        offset = S_skip_heredocs(dump, offset, range.start);
        while (   offset < range.end && source[offset] != copy[i]
               && !(   copy[i] == '\n' && source[offset] == '\r'
                    && source[offset + 1] != '\n')
               && memCHRs("\\\r \t", source[offset]))
            offset++;
        if (   offset >= range.end
            || (source[offset] != copy[i] && source[offset] != '\r'))
        {
            level->count = 0;
            return;
        }
        level->offsets[i] = offset++;
    }

    /* If this isn't the end, then bytes only matched by accident. */
    offset = S_skip_heredocs(dump, offset, range.start);
    while (offset < range.end && memCHRs("\\\r \t", source[offset]))
        offset++;
    if (offset < range.end)
        level->count = 0;
}

/* sublex_push() has switched to a buffer with the contents of a quote. */
void
Perl_token_dump_push(pTHX)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_PUSH;

    yy_token_dump * const dump = PL_parser->token_dump;
    token_dump_level * const level = S_new_level(aTHX_ dump, PL_linestr);

    level->replacement = dump->parts[1];
    S_match_contents(aTHX_ dump, level, PL_linestr, 0, 0, dump->parts[0]);
}

/* sublex_done() is about to switch from the left side of a s/// to the right
 * one. */
void
Perl_token_dump_replacement(pTHX_ const SV *pattern, SV *replacement,
                                  bool evaled)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_REPLACEMENT;

    yy_token_dump * const dump = PL_parser->token_dump;
    token_dump_level * const level = S_level_of(dump, pattern);
    STRLEN index = 0;
    STRLEN tail = 0;

    if (!level)
        return;

    if (evaled) {
        /* scan_subst() has put the code into a "do {...}", with an "eval "
         * before it for each further /e. */
        const char * const start = SvPVX_const(replacement);
        const char * const code = instr(start, "do {");
        assert(code);
        index = code + STRLENs("do {") - start;
        tail = 1;
    }
    S_match_contents(aTHX_ dump, level, replacement, index, tail,
                           level->replacement);
}

/* scan_str() has found the closing delimiter at p. start is where the text
 * after the opening one is. */
void
Perl_token_dump_part(pTHX_ STRLEN start, const char *p)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_PART;

    yy_token_dump * const dump = PL_parser->token_dump;
    const bool second = cBOOL(PL_parser->lex_stuff);
    token_dump_range * const part = &dump->parts[second];

    part->start = start;
    part->end = token_dump_boundary(p);

    if (dump->quote_kind)
        token_dump_claim(second ? TD_REPLACEMENT : TD_CONTENT,
                         part->start, part->end);
}

/* end is the whole line that ends the heredoc, and word is the delimiter in
 * it. */
static void
S_claim_heredoc(pTHX_ yy_token_dump *dump, token_dump_range text,
                      token_dump_range end, token_dump_range word)
{
    STRLEN i = dump->heredoc_count++;

    if (i == dump->heredocs_allocated) {
        dump->heredocs_allocated += i / 2 + 16;
        Renew(dump->heredocs, dump->heredocs_allocated, token_dump_range);
    }
    for (; i && dump->heredocs[i - 1].start > text.start; i--)
        dump->heredocs[i] = dump->heredocs[i - 1];
    dump->heredocs[i].start = text.start;
    dump->heredocs[i].end = end.end;

    dump->parts[0] = text;
    token_dump_claim(TD_HEREDOC_TEXT, text.start, text.end);
    token_dump_claim(TD_HEREDOC_END, word.start, word.end);
}

/* How much text has been read from the file, or 0 if there is no dump. */
STRLEN
Perl_token_dump_source_len(pTHX)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_SOURCE_LEN;

    return TOKEN_DUMP_ON ? SvCUR(PL_parser->token_dump->source) : 0;
}

/* scan_heredoc() has read a heredoc from the file, up to the line that ends
 * it. start is how much of the file had been read before, and the delimiter has
 * delim_len bytes. */
void
Perl_token_dump_heredoc(pTHX_ STRLEN start, STRLEN delim_len)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_HEREDOC;

    yy_token_dump * const dump = PL_parser->token_dump;
    const token_dump_range text = { start, dump->last_chunk };
    const token_dump_range end = { dump->last_chunk, SvCUR(dump->source) };
    const char * const source = SvPVX_const(dump->source);
    token_dump_range word = end;

    while (   word.end - word.start > delim_len
           && (source[word.end - 1] == '\n' || source[word.end - 1] == '\r'))
        word.end--;
    word.start = word.end - delim_len;
    S_claim_heredoc(aTHX_ dump, text, end, word);
}

/* scan_heredoc() has found the heredoc in a buffer, and is about to remove it
 * from there. The text starts at index, and the line that ends it ends at
 * end_index and has a delimiter with delim_len bytes. */
void
Perl_token_dump_heredoc_in(pTHX_ const SV *linestr, STRLEN index,
                                 STRLEN end_index, STRLEN delim_len)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_HEREDOC_IN;

    yy_token_dump * const dump = PL_parser->token_dump;
    const token_dump_level * const level = S_level_of(dump, linestr);
    const char * const buffer = SvPVX_const(linestr);
    STRLEN last_line = end_index - delim_len;
    token_dump_range text, end, word;

    dump->parts[0].start = TD_NOWHERE;
    if (   !level || level->count != SvCUR(linestr)
        || end_index > level->count || !end_index)
    {
        return;
    }

    while (last_line > index && isBLANK(buffer[last_line - 1]))
        last_line--;

    text.start = level->offsets[index];
    text.end = end.start = level->offsets[last_line];
    end.end = level->offsets[end_index - 1];
    if (   text.start == TD_NOWHERE || end.start == TD_NOWHERE
        || end.end == TD_NOWHERE)
    {
        return;
    }
    end.end++;
    word.start = delim_len ? level->offsets[end_index - delim_len] : end.end;
    word.end = end.end;
    /* Include the newline after that line, because S_skip_heredocs() has to
     * get to the start of the next one. */
    if (end_index < level->count && level->offsets[end_index] != TD_NOWHERE)
        end.end = level->offsets[end_index] + 1;
    S_claim_heredoc(aTHX_ dump, text, end, word);
}

/* scan_heredoc() is about to replace each CRLF, LFCR and CR in the buffer with
 * an LF, from index on. */
void
Perl_token_dump_newlines(pTHX_ STRLEN index)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_NEWLINES;

    token_dump_level * const level
        = S_usable_level(aTHX_ PL_parser->token_dump);
    const char * const buffer = SvPVX_const(PL_linestr);
    STRLEN kept = index;

    if (!level)
        return;

    while (index < level->count) {
        const char c = buffer[index];
        level->offsets[kept++] = level->offsets[index++];
        if (index < level->count && (   (c == '\r' && buffer[index] == '\n')
                                     || (c == '\n' && buffer[index] == '\r')))
            index++;
    }
    level->count = kept;
}

/* The line at p starts a POD. */
void
Perl_token_dump_start_pod(pTHX_ const char *p)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_START_POD;

    PL_parser->token_dump->pod_start = token_dump_pos(p);
}

/* The text read last is the =cut line, or the file has ended. */
void
Perl_token_dump_end_pod(pTHX)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_END_POD;

    yy_token_dump * const dump = PL_parser->token_dump;

    token_dump_claim(TD_POD, dump->pod_start, SvCUR(dump->source));
    dump->pod_start = TD_NOWHERE;
}

/* yylex() is about to call yyl_try(). */
void
Perl_token_dump_begin(pTHX_ yy_token_dump_event *event)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_BEGIN;

    yy_token_dump * const dump = PL_parser->token_dump;

    event->linestr = PL_linestr;
    event->index = PL_bufptr - SvPVX_const(PL_linestr);
    event->usable = cBOOL(S_usable_level(aTHX_ dump));
    event->start = token_dump_boundary(PL_bufptr);
    if (event->start == TD_NOWHERE)
        event->start = dump->consumed;
    event->claim_count = dump->claim_count;

    /* A keyword plugin can call the parser from within yyl_try(). */
    event->hint = dump->hint;
    event->quote_kind = dump->quote_kind;
    event->quote_start = dump->quote_start;
    dump->hint = dump->quote_kind = TD_NONE;
}

/* What the text of a token is, going by the token code. */
static token_dump_kind
S_kind_of_token(pTHX_ int token, const YYSTYPE *value)
{
    switch (token) {
    case KW_CATCH:          case KW_CLASS:          case KW_CONTINUE:
    case KW_DEFAULT:        case KW_DEFER:          case KW_DO:
    case KW_ELSE:           case KW_ELSIF:          case KW_FIELD:
    case KW_FINALLY:        case KW_FOR:            case KW_FORMAT:
    case KW_GIVEN:          case KW_IF:             case KW_LOCAL:
    case KW_METHOD_anon:    case KW_METHOD_named:   case KW_MY:
    case KW_PACKAGE:        case KW_REQUIRE:        case KW_SUB_anon:
    case KW_SUB_anon_sig:   case KW_SUB_named:      case KW_SUB_named_sig:
    case KW_TRY:            case KW_UNLESS:         case KW_UNTIL:
    case KW_USE_or_NO:      case KW_WHEN:           case KW_WHILE:
    case LOOPEX:            case PHASER:
        return TD_KEYWORD;

    /* The value of these is the op. */
    case BLKLSTOP:          case FUNC:              case FUNC0:
    case FUNC1:             case LSTOP:             case UNIOP:
        if (value->ival == OP_RETURN)
            return TD_KEYWORD;
        if (   value->ival == OP_NOT
            || OP_IS_FILETEST(value->ival))
        {
            return TD_OPERATOR;
        }
        return TD_BUILTIN;

    case FUNC0OP:           /* __FILE__ and the like */
        return TD_BUILTIN;

    case FUNC0SUB:          case LSTOPSUB:          case NOAMP:
    case UNIOPSUB:
        return TD_FUNCTION;

    case METHCALL:          case METHCALL0:
        return TD_METHOD;

    case BAREWORD:
        return TD_BAREWORD;

    case LABEL:
        return TD_LABEL;

    case PLUGEXPR:          case PLUGSTMT:
        return TD_PLUGIN;

    case THING:
        /* Strings are THINGs, too, but have been claimed as quotes. */
        if (   value->opval && value->opval->op_type == OP_CONST
            && SvVOK(cSVOPx_sv(value->opval)))
        {
            return TD_VERSION;
        }
        return TD_NUMBER;

    case COLONATTR:         case FORMLBRACK:        case FORMRBRACK:
    case HASHBRACK:
    case PERLY_BRACE_CLOSE:     case PERLY_BRACE_OPEN:
    case PERLY_BRACKET_CLOSE:   case PERLY_BRACKET_OPEN:
    case PERLY_PAREN_CLOSE:     case PERLY_PAREN_OPEN:
    case PERLY_SEMICOLON:
        return TD_PUNCTUATION;

    case ANDAND:            case ANDOP:             case ARROW:
    case ADDOP:             case ASSIGNOP:          case BITANDOP:
    case BITOROP:           case CHEQOP:            case CHRELOP:
    case DOLSHARP:          case DORDOR:            case DOTDOT:
    case MATCHOP:           case MULOP:             case NCEQOP:
    case NCRELOP:           case NOTOP:             case OROP:
    case OROR:              case POWOP:             case POSTDEC:
    case POSTINC:           case PREDEC:            case PREINC:
    case REFGEN:            case SHIFTOP:           case YADAYADA:
    case PERLY_AMPERSAND:       case PERLY_COLON:
    case PERLY_COMMA:           case PERLY_DOLLAR:
    case PERLY_EQUAL_SIGN:      case PERLY_EXCLAMATION_MARK:
    case PERLY_MINUS:           case PERLY_PERCENT_SIGN:
    case PERLY_PLUS:            case PERLY_QUESTION_MARK:
    case PERLY_SNAIL:           case PERLY_STAR:
    case PERLY_TILDE:
    case PLUGIN_ADD_OP:         case PLUGIN_ASSIGN_OP:
    case PLUGIN_HIGH_OP:        case PLUGIN_LOGICAL_AND_LOW_OP:
    case PLUGIN_LOGICAL_AND_OP: case PLUGIN_LOGICAL_OR_LOW_OP:
    case PLUGIN_LOGICAL_OR_OP:  case PLUGIN_LOW_OP:
    case PLUGIN_MUL_OP:         case PLUGIN_POW_OP:
    case PLUGIN_REL_OP:
        return TD_OPERATOR;

    /* Other calls of the lexer say what the text of these is, or they don't
     * have any. */
    case ATTRLIST:          case PERLY_DOT:         case PERLY_SLASH:
    case PMFUNC:            case POSTJOIN:          case PREC_LOW:
    case PRIVATEREF:        case PROTOTYPE:         case QWLIST:
    case SUBLEXEND:         case SUBLEXSTART:       case UMINUS:
    case GRAMBARESTMT:      case GRAMBLOCK:         case GRAMEXPR:
    case GRAMFULLSTMT:      case GRAMPROG:          case GRAMSTMTSEQ:
    case GRAMSUBSIGNATURE:
    case YYEMPTY:           case YYEOF:             case YYUNDEF:
    case YYerror:
        return TD_NONE;
    }

    /* The text becomes "unknown" in the output. t/porting/token_kinds.t checks
     * that this doesn't happen. */
    return TD_NONE;
}

/* Claims what is left of the text that yyl_try() has consumed. The text is
 * the source from first up to end or, inside a quote, the part of the source
 * that offsets lists from first up to end. */
static void
S_claim_rest(pTHX_ yy_token_dump *dump, token_dump_kind kind,
                   const STRLEN *offsets, STRLEN first, STRLEN end,
                   STRLEN claim_count)
{
    const char * const source = SvPVX_const(dump->source);
    const STRLEN claims_end = dump->claim_count;
    STRLEN covered = 0;         /* everything before this has been claimed */
    token_dump_range rest = { TD_NOWHERE, TD_NOWHERE };
    STRLEN i;

    /* These are sorted again at the end, so their order doesn't matter. */
    if (claims_end - claim_count > 1)
        qsort(dump->claims + claim_count, claims_end - claim_count,
              sizeof(*dump->claims), S_compare_claims);

    for (i = first; i < end; i++) {
        const STRLEN offset = offsets ? offsets[i] : i;

        if (offset == TD_NOWHERE)
            continue;

        if (!offsets) {
            const STRLEN after = S_skip_heredocs(dump, offset, 0);
            if (after != offset) {
                i = after - 1;
                continue;
            }
        }

        while (   claim_count < claims_end
               && dump->claims[claim_count].range.start <= offset)
        {
            covered = MAX(covered, dump->claims[claim_count].range.end);
            claim_count++;
        }

        if (   rest.start != TD_NOWHERE
            && (offset != rest.end || offset < covered || isSPACE(source[offset])))
        {
            token_dump_claim(kind, rest.start, rest.end);
            rest.start = TD_NOWHERE;
        }

        if (offset < covered || isSPACE(source[offset]))
            continue;

        if (rest.start == TD_NOWHERE)
            rest.start = offset;
        rest.end = offset + 1;
    }

    if (rest.start != TD_NOWHERE)
        token_dump_claim(kind, rest.start, rest.end);
}

/* yyl_try() has returned a token. */
void
Perl_token_dump_end(pTHX_ const yy_token_dump_event *event, int token,
                          const YYSTYPE *value)
{
    PERL_ARGS_ASSERT_TOKEN_DUMP_END;

    yy_token_dump * const dump = PL_parser->token_dump;
    const token_dump_level * const level = S_usable_level(aTHX_ dump);
    const bool usable = level && event->usable;
    const bool in_quote = dump->level_count > 1;
    const STRLEN index = PL_bufptr - SvPVX_const(PL_linestr);
    const token_dump_kind kind
        = dump->hint ? dump->hint : S_kind_of_token(aTHX_ token, value);
    STRLEN end = token_dump_boundary(PL_bufptr);

    if (end == TD_NOWHERE && usable && !in_quote)
        end = SvCUR(dump->source);

    if (dump->quote_kind)
        token_dump_claim(dump->quote_kind, dump->quote_start, end);

    if (usable && kind != TD_NONE && kind != TD_CLAIMED) {
        /* If a quote has ended, the closing bracket that ended it has been
         * claimed, and there was nothing else in this buffer. */
        if (in_quote) {
            if (level->linestr == event->linestr)
                S_claim_rest(aTHX_ dump, kind, level->offsets, event->index,
                                   MIN(index, level->count),
                                   event->claim_count);
        }
        else
            S_claim_rest(aTHX_ dump, kind, NULL, event->start,
                               MIN(end, dump->limit), event->claim_count);
    }

    if (!in_quote) {
        if (end != TD_NOWHERE)
            dump->consumed = MAX(dump->consumed, end);
        if (!token && !PL_parser->rsfp && !PL_parser->filtered)
            dump->complete = TRUE;
    }

    dump->hint = event->hint;
    dump->quote_kind = event->quote_kind;
    dump->quote_start = event->quote_start;
}

/*
 * ex: set ts=8 sts=4 sw=4 et:
 */
