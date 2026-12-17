/* توليد C من شجرة الإسناد. */
#include "yasin.h"

#include <ctype.h>

extern const char runtime_source[];

static void emit_expr(FILE *out, const Expr *e) {
    static const char *const calls[] = {[E_MULTIPLY] = "ys_multiply", [E_ADD] = "ys_add", [E_SUBTRACT] = "ys_subtract"};
    switch (e->kind) {
    case E_NUMBER: fprintf(out, "INT64_C(%lld)", (long long)e->number); break;
    case E_TEXT:
        fputs("((ys_text){\"", out);
        for (size_t i = 0; i < e->text_len; i++) {
            unsigned char c = (unsigned char)e->text[i];
            if (c < 0x80 && (isalnum(c) || c == ' ')) fputc(c, out);
            else fprintf(out, "\\%03o", c);
        }
        fprintf(out, "\", %zu})", e->text_len);
        break;
    case E_NAME: fprintf(out, "n%d", e->name->id); break;
    default:
        fprintf(out, "%s(", calls[e->kind]);
        emit_expr(out, e->left);
        fputs(", ", out);
        emit_expr(out, e->right);
        fprintf(out, ", %d)", e->span.line);
    }
}

void generate_c(FILE *out, const Stmt *program) {
    fputs(runtime_source, out);
    fputs("\nint main(void) {\n", out);
    bool wrote = false;
    for (const Stmt *s = program; s; s = s->next) {
        fputs("    ", out);
        switch (s->kind) {
        case S_WRITE:
            fputs(s->value->type == TYPE_TEXT ? "ys_write_text(" : "ys_write_number(", out);
            emit_expr(out, s->value);
            fputs(");\n", out);
            wrote = true;
            break;
        case S_LET:
            fprintf(out, "%s n%d = ", s->value->type == TYPE_TEXT ? "ys_text" : "int64_t", s->name->id);
            emit_expr(out, s->value);
            fprintf(out, ";\n    (void)n%d;\n", s->name->id);
            break;
        case S_INCREASE: case S_DECREASE:
            fprintf(out, "n%d = %s(n%d, ", s->name->id, s->kind == S_INCREASE ? "ys_add" : "ys_subtract", s->name->id);
            emit_expr(out, s->value);
            fprintf(out, ", %d);\n", s->span.line);
            break;
        }
        /* ما يُكتب في جملة واحدة يأتي في سطر واحد. */
        if (s->ends_sentence) {
            if (wrote) fputs("    ys_end_line();\n", out);
            wrote = false;
        }
    }
    fputs("    return ys_finish();\n}\n", out);
}
