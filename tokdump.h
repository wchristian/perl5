/*    tokdump.h
 *
 *    Copyright (C) 2026 by Larry Wall and others
 *
 *    You may distribute under the terms of either the GNU General Public
 *    License or the Artistic License, as specified in the README file.
 *
 */

/* The hooks for PERL_DUMP_TOKENS that the lexer calls. See tokdump.c. */

/* The kinds of token that are visible outside perl. Their names are in
 * S_kind_names[] in tokdump.c, and perltokens.pod documents their meaning.
 * Programs that read the dump rely on that meaning, so changes to the lexer
 * must not change it. */
typedef enum {
    TD_NONE,                    /* the lexer hasn't said what it is */
    TD_ATTRIBUTE,
    TD_ATTRIBUTE_ARGUMENTS,
    TD_BAREWORD,
    TD_BOM,
    TD_BUILTIN,
    TD_COMMAND,
    TD_COMMENT,
    TD_CONTENT,
    TD_END_MARKER,
    TD_FILEHANDLE,
    TD_FORMAT_LINE,
    TD_FORMAT_NAME,
    TD_FUNCTION,
    TD_GLOB,
    TD_HEREDOC,
    TD_HEREDOC_END,
    TD_HEREDOC_TEXT,
    TD_KEYWORD,
    TD_LABEL,
    TD_MATCH,
    TD_METHOD,
    TD_MODIFIERS,
    TD_NUMBER,
    TD_OPERATOR,
    TD_PACKAGE,
    TD_PLUGIN,
    TD_POD,
    TD_PROTOTYPE,
    TD_PUNCTUATION,
    TD_QUOTE_OPERATOR,
    TD_QUOTED_WORD,
    TD_READLINE,
    TD_REGEX,
    TD_REPLACEMENT,
    TD_STRING,
    TD_SUB_NAME,
    TD_SUBSTITUTION,
    TD_TRANSLITERATION,
    TD_UNKNOWN,
    TD_VARIABLE,
    TD_VERSION,
    TD_WORD_LIST,
    TD_KIND_COUNT,
    TD_CLAIMED                  /* only a hint: all of its text is claimed */
} token_dump_kind;

/* A stretch of the source text, as offsets into yy_token_dump.source. */
typedef struct {
    STRLEN start;
    STRLEN end;
} token_dump_range;

typedef struct {
    token_dump_range range;
    STRLEN order;               /* how many claims were made before it */
    token_dump_kind kind;
} token_dump_claim_t;

/* The lexer reads the contents of a quote from a copy, in which some
 * characters of the source are missing. So there is one of these for the
 * file's own line buffer, and one for each quote that is being lexed. */
typedef struct {
    const SV *linestr;          /* identifies the buffer, holds no refcount */
    STRLEN *offsets;            /* where each byte of the buffer is in the
                                   source, or TD_NOWHERE */
    STRLEN count;               /* if this isn't the length of the buffer,
                                   the offsets are wrong */
    STRLEN allocated;
    token_dump_range replacement; /* the right side of a s/// */
} token_dump_level;

/* What has been seen of a source file. yy_parser.token_dump points to it. */
struct yy_token_dump {
    SV *file;
    SV *source;                 /* all text read from the file so far */
    STRLEN last_chunk;          /* where the text read last starts */
    STRLEN consumed;            /* how far the lexer has got */
    STRLEN limit;               /* where __END__ ends, or TD_NOWHERE */
    STRLEN pod_start;           /* of the POD being read, or TD_NOWHERE */
    bool skip_newline;          /* the next chunk isn't from the file */
    line_t skipped_lines;       /* what -x has skipped */
    line_t filtered_from;       /* first line that a source filter changed */
    Pid_t pid;
    bool complete;

    token_dump_level *levels;
    I32 level_count;
    I32 levels_allocated;

    /* The text of all heredocs and the lines that end them, by position. */
    token_dump_range *heredocs;
    STRLEN heredoc_count;
    STRLEN heredocs_allocated;

    token_dump_claim_t *claims;
    STRLEN claim_count;
    STRLEN claims_allocated;

    /* These describe the token that the lexer is working on. */
    token_dump_kind hint;       /* overrides what its token code says */
    token_dump_kind quote_kind; /* TD_NONE if it isn't a quote */
    STRLEN quote_start;
    token_dump_range parts[2];  /* the text between the quote's delimiters */
};

/* The state before a call of yyl_try(), for token_dump_end(). */
struct yy_token_dump_event {
    const SV *linestr;
    STRLEN index;
    STRLEN start;
    STRLEN claim_count;
    bool usable;                /* whether there were offsets */
    token_dump_kind hint;
    token_dump_kind quote_kind;
    STRLEN quote_start;
};

#define TD_NOWHERE ((STRLEN)-1)

/* Nearly all runs of perl don't dump tokens, so every hook starts with this
 * check and does nothing else. */
#define TOKEN_DUMP_ON  UNLIKELY(PL_parser->token_dump != NULL)

/* Where the byte at p is in the source. Take this before calling anything
 * that can read more lines, because that can move the buffer. */
#define TOKEN_DUMP_POS(p)  (TOKEN_DUMP_ON ? token_dump_pos(p) : TD_NOWHERE)

/* Says that the text from the position from up to the pointer end is a token
 * of this kind. */
#define TOKEN_DUMP_FROM(kind, from, end)                                    \
    STMT_START {                                                            \
        if (TOKEN_DUMP_ON)                                                  \
            token_dump_claim(kind, from, token_dump_boundary(end));         \
    } STMT_END

/* The same for text that starts at the pointer p. */
#define TOKEN_DUMP(kind, p, end)                                            \
    TOKEN_DUMP_FROM(kind, token_dump_pos(p), end)

/* Says what the token is that the current call of yyl_try() returns, where
 * its code alone doesn't tell. */
#define TOKEN_DUMP_HINT(k)                                                  \
    STMT_START {                                                            \
        if (TOKEN_DUMP_ON)                                                  \
            PL_parser->token_dump->hint = (k);                              \
    } STMT_END

/* Says that the current call of yyl_try() is reading a quote of this kind,
 * which starts at p. */
#define TOKEN_DUMP_QUOTE(k, p)                                              \
    STMT_START {                                                            \
        if (TOKEN_DUMP_ON) {                                                \
            PL_parser->token_dump->quote_kind = (k);                        \
            PL_parser->token_dump->quote_start = token_dump_pos(p);         \
        }                                                                   \
    } STMT_END

/*
 * ex: set ts=8 sts=4 sw=4 et:
 */
