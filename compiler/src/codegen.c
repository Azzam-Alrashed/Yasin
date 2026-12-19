/* توليد C من شجرة الإسناد. */
#include "yasin.h"

#include <ctype.h>

extern const char runtime_source[], net_source[], web_source[];

static const char *c_type(TypeVar *t) {
    switch (type_of(t)) {
    case TYPE_TEXT: return "ys_text";
    case TYPE_LIST: return "ys_list";
    case TYPE_RECORD: return "ys_item *";
    default: return "int64_t";
    }
}

/* حقل ys_item الذي يحمل قيمة من هذا النوع. */
static const char *member(TypeVar *t) {
    switch (type_of(t)) {
    case TYPE_TEXT: return "text";
    case TYPE_LIST: return "list";
    case TYPE_RECORD: return "record";
    default: return "number";
    }
}

static void emit_expr(FILE *out, const Expr *e);

/* نوع الاسم في C: ما قد يكون خطأً يُحمل في ys_result. */
static const char *symbol_type(const Symbol *s) { return s->fallible ? "ys_result" : c_type(s->type); }

/* الأسماء الخفية لما فُحص بـ«إن كان … خطأً»، تُعلن قبل الشرط في سطره. */
static void declare_checks(FILE *out, const Branch *b) {
    for (; b; b = b->next)
        if (b->condition && b->condition->kind == E_IS_ERROR && b->condition->name)
            fprintf(out, "ys_result n%d; ", b->condition->name->id);
}

static void emit_call(FILE *out, const char *name, const Expr *a, const Expr *b, int line) {
    fprintf(out, "%s(", name);
    emit_expr(out, a);
    if (b) { fputs(", ", out); emit_expr(out, b); }
    if (line) fprintf(out, ", %d", line);
    fputc(')', out);
}

static void emit_expr(FILE *out, const Expr *e) {
    static const char *const calls[] = {
        [E_MULTIPLY] = "ys_multiply", [E_ADD] = "ys_add", [E_SUBTRACT] = "ys_subtract", [E_REMAINDER] = "ys_remainder",
    };
    static const char *const compare[] = {
        [E_GREATER] = ">", [E_LESS] = "<", [E_AT_LEAST] = ">=", [E_AT_MOST] = "<=", [E_EQUAL] = "==", [E_NOT_EQUAL] = "!=",
    };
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
    case E_NAME:
        fprintf(out, "n%d", e->name->id);
        if (e->unwrap) fprintf(out, ".value.%s", member(e->type));
        break;
    case E_ERROR:
        fputs("((ys_result){.failed = true, .reason = ", out);
        emit_expr(out, e->left);
        fputs("})", out);
        break;
    case E_IS_ERROR:
        if (!e->left->may_fail) { fputs("false", out); break; }
        if (e->name) fprintf(out, "(n%d = ", e->name->id);
        else fputc('(', out);
        emit_expr(out, e->left);
        fputs(").failed", out);
        break;
    case E_PERFORM:
        fprintf(out, "p%d(", e->procedure->id);
        if (e->left) emit_expr(out, e->left);
        if (e->right) { fputs(", ", out); emit_expr(out, e->right); }
        fputc(')', out);
        break;
    case E_OPEN_SERVER:
        fputs("ys_open_server(", out);
        emit_expr(out, e->left);
        fputc(')', out);
        break;
    case E_READ_FILE:
        fputs("ys_read_file(", out);
        emit_expr(out, e->left);
        fputc(')', out);
        break;
    case E_REASON:
        fputc('(', out);
        emit_expr(out, e->left);
        fputs(").reason", out);
        break;
    case E_MULTIPLY: case E_ADD: case E_SUBTRACT: case E_REMAINDER:
        emit_call(out, calls[e->kind], e->left, e->right, e->span.line);
        break;
    case E_JOIN:
        fputs("ys_join(", out);
        emit_expr(out, e->left);
        fputs(", ", out);
        if (type_of(e->right->type) == TYPE_NUMBER) {
            fputs("ys_number_text(", out);
            emit_expr(out, e->right);
            fputc(')', out);
        } else emit_expr(out, e->right);
        fputc(')', out);
        break;
    case E_LIST: case E_RECORD:
        if (!e->item_count) { fputs("((ys_list){0})", out); break; }
        fprintf(out, "%s(%d, (ys_item[]){", e->kind == E_LIST ? "ys_list_of" : "ys_record_of", e->item_count);
        for (int i = 0; i < e->item_count; i++) {
            fprintf(out, "%s{.%s = ", i ? ", " : "", member(e->items[i]->type));
            emit_expr(out, e->items[i]);
            fputc('}', out);
        }
        fputs("})", out);
        break;
    case E_FIRST:
        fputs("ys_first(", out);
        emit_expr(out, e->left);
        fprintf(out, ", %d).%s", e->span.line, member(e->type));
        break;
    case E_REST:
        fputs("ys_rest(", out);
        emit_expr(out, e->left);
        fprintf(out, ", %d)", e->span.line);
        break;
    case E_EMPTY:
        fputs("((", out);
        emit_expr(out, e->left);
        fprintf(out, ").len %s 0)", e->number ? "!=" : "==");
        break;
    case E_COUNT:
        fputs("(int64_t)(", out);
        emit_expr(out, e->left);
        fputs(").len", out);
        break;
    case E_APPEND:
        fputs("ys_append(", out);
        emit_expr(out, e->left);
        fprintf(out, ", (ys_item){.%s = ", member(e->right->type));
        emit_expr(out, e->right);
        fputs("})", out);
        break;
    case E_FIELD:
        fputc('(', out);
        emit_expr(out, e->left);
        fprintf(out, ")[%d].%s", e->field, member(e->type));
        break;
    case E_LETTERS:
        fputs("ys_letter_count(", out);
        emit_expr(out, e->left);
        fputc(')', out);
        break;
    case E_NEGATE:
        fputs("ys_subtract(0, ", out);
        emit_expr(out, e->left);
        fprintf(out, ", %d)", e->span.line);
        break;
    case E_CALL: case E_IS: {
        char name[16];
        snprintf(name, sizeof name, "d%d", e->definition->id);
        emit_call(out, name, e->left, e->right, 0);
        break;
    }
    case E_IS_NOT:
        fprintf(out, "!d%d(", e->definition->id);
        emit_expr(out, e->left);
        fputc(')', out);
        break;
    case E_EQUAL: case E_NOT_EQUAL:
        if (type_of(e->left->type) == TYPE_TEXT) {
            fputs(e->kind == E_EQUAL ? "" : "!", out);
            emit_call(out, "ys_same_text", e->left, e->right, 0);
            break;
        }
        /* fallthrough */
    default:
        fputc('(', out);
        emit_expr(out, e->left);
        fprintf(out, " %s ", compare[e->kind]);
        emit_expr(out, e->right);
        fputc(')', out);
    }
}

static void emit_block(FILE *out, const Stmt *s, int depth);

static void indent(FILE *out, int depth) {
    for (int i = 0; i < depth; i++) fputs("    ", out);
}

/* ما يُكتب في جملة واحدة يأتي في سطر واحد، فلكل فرع سطره. */
static void emit_block(FILE *out, const Stmt *s, int depth) {
    bool wrote = false, called = false;
    for (; s; s = s->next) {
        indent(out, depth);
        switch (s->kind) {
        case S_WRITE: case S_APPEND_FILE:
            if (s->file) {
                fputs("ys_write_file(", out);
                emit_expr(out, s->file);
                fputs(", ", out);
                if (type_of(s->value->type) != TYPE_TEXT) fputs("ys_number_text(", out);
                emit_expr(out, s->value);
                if (type_of(s->value->type) != TYPE_TEXT) fputc(')', out);
                fprintf(out, ", %s, %d);\n", s->kind == S_APPEND_FILE ? "true" : "false", s->span.line);
                break;
            }
            fputs(type_of(s->value->type) == TYPE_TEXT ? "ys_write_text(" : "ys_write_number(", out);
            emit_expr(out, s->value);
            fputs(");\n", out);
            wrote = true;
            break;
        case S_LET:
            called |= s->value->kind == E_PERFORM; /* قد يكتب الإجراء */
            fprintf(out, "%s n%d = ", symbol_type(s->name), s->name->id);
            emit_expr(out, s->value);
            fprintf(out, ";\n");
            indent(out, depth);
            fprintf(out, "(void)n%d;\n", s->name->id);
            break;
        case S_INCREASE: case S_DECREASE:
            fprintf(out, "n%d = %s(n%d, ", s->name->id, s->kind == S_INCREASE ? "ys_add" : "ys_subtract", s->name->id);
            emit_expr(out, s->value);
            fprintf(out, ", %d);\n", s->span.line);
            break;
        case S_IF:
            declare_checks(out, s->branches);
            for (const Branch *b = s->branches; b; b = b->next) {
                if (b->condition) {
                    fputs(b == s->branches ? "if (" : " else if (", out);
                    emit_expr(out, b->condition);
                    fputs(") {\n", out);
                } else fputs(" else {\n", out);
                emit_block(out, b->body, depth + 1);
                indent(out, depth);
                fputc('}', out);
            }
            fputc('\n', out);
            break;
        case S_FOR:
            if (!s->limit) { /* «لكلِّ عددٍ في الأعدادِ» */
                fputs("for (ys_list ys_l = ", out);
                emit_expr(out, s->value);
                fputs("; ys_l.len; ys_l.items++, ys_l.len--) {\n", out);
                indent(out, depth + 1);
                fprintf(out, "%s n%d = ys_l.items[0].%s;\n", c_type(s->name->type), s->name->id, member(s->name->type));
                indent(out, depth + 1);
                fprintf(out, "(void)n%d;\n", s->name->id);
                emit_block(out, s->body, depth + 1);
                indent(out, depth);
                fputs("}\n", out);
                break;
            }
            /* عدّاد خفي، فلا يتجاوز آخرَ المدى ولا يفيض إن كان أكبر عدد. */
            fputs("for (int64_t ys_i = ", out);
            emit_expr(out, s->value);
            fputs(", ys_last = ", out);
            emit_expr(out, s->limit);
            fprintf(out, "; ys_i <= ys_last; ys_i++) {\n");
            indent(out, depth + 1);
            fprintf(out, "int64_t n%d = ys_i;\n", s->name->id);
            indent(out, depth + 1);
            fprintf(out, "(void)n%d;\n", s->name->id);
            emit_block(out, s->body, depth + 1);
            indent(out, depth + 1);
            fputs("if (ys_i == ys_last) break;\n", out);
            indent(out, depth);
            fputs("}\n", out);
            break;
        case S_CALL:
            fprintf(out, "p%d(", s->procedure->id);
            if (s->value) emit_expr(out, s->value);
            if (s->limit) { fputs(", ", out); emit_expr(out, s->limit); }
            fputs(");\n", out);
            called = true;
            break;
        case S_SEND:
            fputs("ys_send(", out);
            if (type_of(s->value->type) != TYPE_TEXT) fputs("ys_number_text(", out);
            emit_expr(out, s->value);
            if (type_of(s->value->type) != TYPE_TEXT) fputc(')', out);
            fprintf(out, ", %lld);\n", s->limit ? (long long)s->limit->number : 0LL);
            break;
        case S_SERVE:
            fputs("ys_serve(", out);
            emit_expr(out, s->value);
            fprintf(out, ", %d);\n", s->span.line);
            break;
        case S_RETURN:
            fputs("return ", out);
            emit_expr(out, s->value);
            fputs(";\n", out);
            break;
        case S_WHILE:
            fputs("while (", out);
            emit_expr(out, s->value);
            fputs(") {\n", out);
            emit_block(out, s->body, depth + 1);
            indent(out, depth);
            fputs("}\n", out);
            break;
        }
        if (s->ends_sentence) {
            if (wrote) { indent(out, depth); fputs("ys_end_line();\n", out); }
            else if (called) { indent(out, depth); fputs("ys_end_sentence();\n", out); }
            wrote = called = false;
        }
    }
}

static void emit_procedure_signature(FILE *out, const Procedure *p) {
    fprintf(out, "static %s p%d(", p->result ? c_type(p->result) : "void", p->id);
    for (int i = 0; i < p->param_count; i++)
        fprintf(out, "%s%s n%d", i ? ", " : "", c_type(p->params[i]->type), p->params[i]->id);
    if (!p->param_count) fputs("void", out);
    fputc(')', out);
}

static void emit_signature(FILE *out, const Definition *d) {
    fprintf(out, "static %s d%d(", d->kind == D_ADJECTIVE ? "bool" : d->fallible ? "ys_result" : c_type(d->type), d->id);
    for (int i = 0; i < d->param_count; i++)
        fprintf(out, "%s%s n%d", i ? ", " : "", c_type(d->params[i]->type), d->params[i]->id);
    fputc(')', out);
}

static bool expr_serves(const Expr *e) {
    return e && (e->kind == E_OPEN_SERVER || expr_serves(e->left) || expr_serves(e->right));
}

static bool block_serves(const Stmt *s) {
    for (; s; s = s->next) {
        if (s->kind == S_SERVE || expr_serves(s->value) || block_serves(s->body)) return true;
        for (const Branch *b = s->branches; b; b = b->next)
            if (block_serves(b->body)) return true;
    }
    return false;
}

/* يعطي مترجم C ما يحتاجه البرنامج: الشبكة وخيوطها لمن يخدم صفحات فقط. */
bool program_serves(const Program *program) { return program->pages || block_serves(program->commands); }

void generate_c(FILE *out, const Program *program) {
    fputs(runtime_source, out);
    bool web = program_serves(program);
    if (web) {
        fputs(net_source, out);
        fputs(web_source, out);
    }
    for (const Definition *d = program->definitions; d; d = d->next) {
        emit_signature(out, d);
        fputs(";\n", out);
    }
    for (const Definition *d = program->definitions; d; d = d->next) {
        emit_signature(out, d);
        fputs(" {\n", out);
        fputs("    ", out);
        declare_checks(out, d->branches);
        fputc('\n', out);
        for (const Branch *b = d->branches; b; b = b->next) {
            if (d->kind == D_ADJECTIVE) {
                fputs("    return ", out);
                emit_expr(out, b->condition);
                fputs(";\n", out);
                continue;
            }
            if (b->condition) {
                fputs("    if (", out);
                emit_expr(out, b->condition);
                fputs(") ", out);
            } else fputs("    ", out);
            fputs("return ", out);
            if (d->fallible && b->value->kind != E_ERROR) { /* قيمة سليمة من تعريف قد يخطئ */
                fprintf(out, "(ys_result){.value = {.%s = ", member(b->value->type));
                emit_expr(out, b->value);
                fputs("}}", out);
            } else emit_expr(out, b->value);
            fputs(";\n", out);
        }
        fputs("}\n", out);
    }
    for (const Procedure *p = program->procedures; p; p = p->next) {
        emit_procedure_signature(out, p);
        fputs(";\n", out);
    }
    for (const Procedure *p = program->procedures; p; p = p->next) {
        emit_procedure_signature(out, p);
        fputs(" {\n    ys_enter();\n", out);
        /* «أرجِعْ» آخر الجسم، فيُنقص العمق قبلها */
        const Stmt *last = p->body;
        while (last->next) last = last->next;
        if (last->kind == S_RETURN) {
            for (const Stmt *s = p->body; s != last; s = s->next) {
                Stmt one = *s;
                one.next = NULL;
                emit_block(out, &one, 1);
            }
            fprintf(out, "    %s ys_value = ", c_type(p->result));
            emit_expr(out, last->value);
            fputs(";\n    ys_depth--;\n    return ys_value;\n", out);
        } else {
            emit_block(out, p->body, 1);
            fputs("    ys_depth--;\n", out);
        }
        fputs("}\n", out);
    }
    for (const Procedure *p = program->pages; p; p = p->next) {
        fprintf(out, "static void g%d(void) {\n    ys_enter();\n", p->id);
        emit_block(out, p->body, 1);
        fprintf(out, "    ys_depth--;\n}\nstatic ys_page_entry e%d = {g%d};\n", p->id, p->id);
    }
    fputs("\nint main(void) {\n", out);
    if (program->definitions || program->procedures) fputs("    ys_guard_stack();\n", out);
    for (const Procedure *p = program->pages; p; p = p->next) {
        fputs("    ys_page(\"", out);
        for (size_t i = 0; i < p->page_len; i++) fprintf(out, "\\%03o", (unsigned char)p->page[i]);
        fprintf(out, "\", &e%d);\n", p->id);
    }
    emit_block(out, program->commands, 1);
    fputs("    return ys_finish();\n}\n", out);
}
