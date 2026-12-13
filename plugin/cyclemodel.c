/*
 * Generic cycle-cost model plugin for QEMU (system mode).
 *
 * The plugin contains no core-specific constants. Instruction costs come from
 * a timing file (see the models directory and scripts/tmc.py, which compiles the
 * TOML description into the flat .tm format read here).
 *
 * Arguments:
 *   model=<file.tm>          compiled timing description (required)
 *   hz=<N[k|m|g]>            core clock, overrides the model (default 100m)
 *   wait=<base>:<size>:<fetch_ws>:<data_ws>   wait states per memory transfer
 *                            in an address range (repeatable, overrides model)
 *   marker=<addr>            a 32-bit store to <addr> logs "MARK <val> <cycles>";
 *                            value 0xFFFFFFFF additionally stops virtual-time updates
 *   quantum=<cycles>         cycles between virtual-clock updates (default 1000)
 *   timectl=on|off           drive QEMU virtual time (default on)
 *   bound=min|mid|max        value used for range parameters (default min)
 *   report=on                at exit print executed instructions per rule and
 *                            the mnemonics that used the default cost
 *   trace=on                 print the classification of every translated
 *                            instruction to stderr (debugging)
 *
 * SIL Kit (only when built with SIL Kit, see scripts/build_plugin.sh):
 *   silkit=<name>            join a SIL Kit registry as participant <name>
 *   silkit-uri=<uri>         registry URI (default silkit://localhost:8501)
 *   silkit-topic=<prefix>    topic prefix (default cyclemodel; <prefix>/tx and
 *                            <prefix>/rx are used)
 *   silkit-log=<file>        also write every published transaction as JSONL
 *   io=<base>:<size>         address range forwarded as bus transactions
 *                            (repeatable; without it, real MMIO accesses are
 *                            forwarded)
 *
 * Timing file format (one directive per line, '#' starts a comment):
 *   hz <n>
 *   default <cycles>
 *   param <name> <min> <max>   range parameter (the documentation gives a range,
 *                              not a formula), usable in expressions by name;
 *                              the bound= option selects min, mid or max
 *   wait <base> <size> <fetch_ws> <data_ws>
 *   rule <name>
 *     mv <mask> <value>      instruction word match, repeatable (first rule wins)
 *     mn <regex>             mnemonic match (first token of the disassembly)
 *     tx <regex>             match on the whole disassembly text; together with
 *                            mn both must match
 *     cycles <expr>          constant or expression over the operand value n
 *                            (+ - * / % << >> & | ^ == != < > <= >=, parentheses;
 *                            comparisons give 0 or 1)
 *     n imm|reg <lsb> <width>   operand n = encoding field (immediate / register index)
 *     n last                 operand n = last disassembly operand (number or register)
 *     n reglist              operand n = number of registers in the "{...}" list
 *     branch <expr>          conditional branch, add <expr> cycles if taken
 *     mem                    load/store: add data wait states, watch the marker
 *   end
 *   pair <name>              pipelining of neighbouring instructions
 *     prev <rule>...         rules of the first instruction
 *     next <rule>...         rules of the following instruction
 *     discount <cycles>      cycles removed from the following instruction
 *     independent            only if the following instruction's address does
 *                            not use the first instruction's destination register
 *   end
 *
 * Copyright (c) 2026 jrvrc
 *
 * The scaled-number option parsing and the pattern of driving QEMU's virtual
 * time with qemu_plugin_update_ns() follow contrib/plugins/ips.c of QEMU,
 * Copyright (c) 2023 Linaro Ltd, GPL-2.0-or-later.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>

#include "silkit_bridge.h"

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

/* ---- cost expressions: integers, n, + - * / % << >> & | ^ ( ) ---- */

typedef struct Node {
    char op;            /* 'c' constant, 'n' operand, 'p' range parameter, else binary operator (see prec_of) */
    int64_t val;        /* constant value, or parameter index for 'p' */
    struct Node *l, *r;
} Node;

typedef struct {
    const char *p;
    bool err;
} Parser;

/* Range parameters: the documentation gives a range, not a formula. */
typedef struct {
    char *name;
    int64_t lo, hi;
} Param;

typedef enum { BOUND_MIN, BOUND_MID, BOUND_MAX } Bound;

static GArray *params;
static Bound bound = BOUND_MIN;

static int find_param(const char *name, size_t len)
{
    for (guint i = 0; i < params->len; i++) {
        const Param *p = &g_array_index(params, Param, i);
        if (strlen(p->name) == len && !strncmp(p->name, name, len)) {
            return (int)i;
        }
    }
    return -1;
}

static int64_t param_value(int idx)
{
    const Param *p = &g_array_index(params, Param, idx);

    switch (bound) {
    case BOUND_MAX: return p->hi;
    case BOUND_MID: return (p->lo + p->hi) / 2;
    default: return p->lo;
    }
}

static Node *parse_expr(Parser *ps, int min_prec);

static Node *mk(char op, int64_t v, Node *l, Node *r)
{
    Node *n = g_new0(Node, 1);
    n->op = op;
    n->val = v;
    n->l = l;
    n->r = r;
    return n;
}

static void skip_ws(Parser *ps)
{
    while (isspace((unsigned char)*ps->p)) {
        ps->p++;
    }
}

static Node *parse_atom(Parser *ps)
{
    skip_ws(ps);
    if (*ps->p == '(') {
        ps->p++;
        Node *e = parse_expr(ps, 0);
        skip_ws(ps);
        if (*ps->p != ')') {
            ps->err = true;
        } else {
            ps->p++;
        }
        return e;
    }
    if (isalpha((unsigned char)*ps->p) || *ps->p == '_') {
        const char *s = ps->p;
        size_t len = 0;
        int idx;

        while (isalnum((unsigned char)s[len]) || s[len] == '_') {
            len++;
        }
        ps->p += len;
        if (len == 1 && s[0] == 'n') {
            return mk('n', 0, NULL, NULL);
        }
        idx = find_param(s, len);
        if (idx < 0) {
            ps->err = true;
            return mk('c', 0, NULL, NULL);
        }
        return mk('p', idx, NULL, NULL);
    }
    if (isdigit((unsigned char)*ps->p)) {
        char *end;
        int64_t v = strtoll(ps->p, &end, 0);
        ps->p = end;
        return mk('c', v, NULL, NULL);
    }
    ps->err = true;
    return mk('c', 0, NULL, NULL);
}

static int prec_of(const char *p, char *op, int *len)
{
    /* op codes: 'L' = <<, 'R' = >>, '=' = ==, '!' = !=, 'l' = <=, 'g' = >= */
    *len = 1;
    switch (*p) {
    case '|': *op = '|'; return 1;
    case '^': *op = '^'; return 2;
    case '&': *op = '&'; return 3;
    case '=':
        if (p[1] == '=') {
            *op = '=';
            *len = 2;
            return 4;
        }
        return -1;
    case '!':
        if (p[1] == '=') {
            *op = '!';
            *len = 2;
            return 4;
        }
        return -1;
    case '<':
        if (p[1] == '<') {
            *op = 'L';
            *len = 2;
            return 6;
        }
        if (p[1] == '=') {
            *op = 'l';
            *len = 2;
            return 5;
        }
        *op = '<';
        return 5;
    case '>':
        if (p[1] == '>') {
            *op = 'R';
            *len = 2;
            return 6;
        }
        if (p[1] == '=') {
            *op = 'g';
            *len = 2;
            return 5;
        }
        *op = '>';
        return 5;
    case '+': *op = '+'; return 7;
    case '-': *op = '-'; return 7;
    case '*': *op = '*'; return 8;
    case '/': *op = '/'; return 8;
    case '%': *op = '%'; return 8;
    default: return -1;
    }
}

static Node *parse_expr(Parser *ps, int min_prec)
{
    Node *lhs = parse_atom(ps);

    for (;;) {
        char op;
        int len, prec;

        skip_ws(ps);
        prec = prec_of(ps->p, &op, &len);
        if (prec < 0 || prec < min_prec) {
            return lhs;
        }
        ps->p += len;
        lhs = mk(op, 0, lhs, parse_expr(ps, prec + 1));
    }
}

static int64_t eval(const Node *n, int64_t v)
{
    int64_t a, b;

    if (n->op == 'c') {
        return n->val;
    }
    if (n->op == 'n') {
        return v;
    }
    if (n->op == 'p') {
        return param_value((int)n->val);
    }
    a = eval(n->l, v);
    b = eval(n->r, v);
    switch (n->op) {
    case '+': return a + b;
    case '-': return a - b;
    case '*': return a * b;
    case '/': return b ? a / b : 0;
    case '%': return b ? a % b : 0;
    case '<': return a < b;
    case '>': return a > b;
    case 'l': return a <= b;
    case 'g': return a >= b;
    case '=': return a == b;
    case '!': return a != b;
    case 'L': return a << (b & 63);
    case 'R': return a >> (b & 63);
    case '&': return a & b;
    case '|': return a | b;
    case '^': return a ^ b;
    }
    return 0;
}

/* ---- model ---- */

typedef enum { N_NONE, N_IMM, N_REG, N_LAST, N_REGLIST } NKind;

typedef struct {
    uint32_t mask, value;
} MV;

typedef struct {
    char *name;
    GArray *mv;
    GRegex *mn;
    GRegex *tx;
    Node *cycles;
    NKind nk;
    int lsb, width;
    bool branch, mem;
    Node *taken_expr;
    struct qemu_plugin_scoreboard *hits_sb;
    qemu_plugin_u64 hits;
} Rule;

/*
 * Pairing: an instruction of class `next` that directly follows one of class
 * `prev` (within one translation block) costs `discount` cycles less,
 * optionally only if it does not use the destination register of the first
 * instruction to compute its address (load/store pipelining).
 */
typedef struct {
    char *name;
    GPtrArray *prev_names, *next_names;   /* rule names, resolved after loading */
    GPtrArray *prev, *next;               /* Rule * */
    uint64_t discount;
    bool independent;
} Pair;

typedef struct {
    uint64_t base, size;
    uint32_t fetch_ws, data_ws;
} WaitRegion;

typedef struct {
    uint64_t cycles;
    uint64_t insns;
} vCPUCount;

typedef struct {
    const Rule *rule;
    struct qemu_plugin_register *reg;
} DynData;

typedef struct {
    uint64_t fallthrough;
    uint64_t taken_extra;
} BranchData;

static GPtrArray *rules;
static GPtrArray *pairs;
static GArray *regions;
static uint64_t default_cycles = 1;
static uint64_t hz = 100000000ULL;
static bool hz_from_cli;
static uint64_t marker_addr = UINT64_MAX;
static uint64_t quantum = 1000;
static bool timectl = true;
static bool report;
static bool trace;
static GHashTable *unmatched;     /* text of instructions that used the default cost */
static struct qemu_plugin_scoreboard *default_hits_sb;
static qemu_plugin_u64 default_hits;
static bool time_frozen;     /* set by marker value 0xFFFFFFFF (end of run) */
static const void *time_handle;

static char *silkit_name;
static char *silkit_uri;
static char *silkit_prefix;
static char *silkit_log;
#ifdef HAVE_SILKIT
static SilKitBridge *silkit_bridge;
static GArray *io_regions;
static uint64_t io_seq;
#endif

static struct qemu_plugin_scoreboard *vcpus;
static qemu_plugin_u64 cycles_u64, insns_u64;

/* Single-hart model: plain globals for the non-inline state. */
static const BranchData *pending_branch;
static uint64_t last_update_cycles;
static GPtrArray *regs_by_index;
static GHashTable *regs_by_name;
static GByteArray *regbuf;

static uint64_t cur_cycles(void)
{
    return qemu_plugin_u64_sum(cycles_u64);
}

static void add_cycles(uint64_t n)
{
    qemu_plugin_u64_add(cycles_u64, 0, n);
}

static const WaitRegion *find_region(uint64_t addr)
{
    for (guint i = 0; i < regions->len; i++) {
        const WaitRegion *r = &g_array_index(regions, WaitRegion, i);
        if (addr >= r->base && addr - r->base < r->size) {
            return r;
        }
    }
    return NULL;
}

static void push_time(void)
{
    uint64_t c = cur_cycles();

    last_update_cycles = c;
    if (timectl && !time_frozen) {
        qemu_plugin_update_ns(time_handle,
                              (int64_t)((double)c * 1e9 / (double)hz));
    }
}

/* Start of every TB: resolve a taken branch of the previous TB, update time. */
static void tb_start_cb(unsigned int vcpu_index, void *udata)
{
    uint64_t pc = (uint64_t)(uintptr_t)udata;

    if (pending_branch) {
        if (pc != pending_branch->fallthrough) {
            add_cycles(pending_branch->taken_extra);
        }
        pending_branch = NULL;
    }
    if (cur_cycles() - last_update_cycles >= quantum) {
        push_time();
    }
}

static void branch_cb(unsigned int vcpu_index, void *udata)
{
    pending_branch = udata;
}

static uint64_t read_reg(struct qemu_plugin_register *h)
{
    uint64_t v = 0;

    g_byte_array_set_size(regbuf, 0);
    if (h && qemu_plugin_read_register(h, regbuf) > 0) {
        for (guint i = 0; i < regbuf->len && i < 8; i++) {
            v |= (uint64_t)regbuf->data[i] << (8 * i);
        }
    }
    return v;
}

static void dyn_cb(unsigned int vcpu_index, void *udata)
{
    const DynData *d = udata;

    add_cycles((uint64_t)eval(d->rule->cycles, (int64_t)read_reg(d->reg)));
}

#ifdef HAVE_SILKIT
static uint64_t cycle_to_ns(uint64_t c)
{
    return (uint64_t)((double)c * 1e9 / (double)hz);
}

static bool io_range_match(uint64_t addr)
{
    for (guint i = 0; i < io_regions->len; i++) {
        const WaitRegion *r = &g_array_index(io_regions, WaitRegion, i);
        if (addr >= r->base && addr - r->base < r->size) {
            return true;
        }
    }
    return false;
}

/* With explicit io= ranges forward those addresses; otherwise real MMIO. */
static bool forward_access(uint64_t addr, qemu_plugin_meminfo_t info)
{
    if (io_regions->len) {
        return io_range_match(addr);
    }
    struct qemu_plugin_hwaddr *h = qemu_plugin_get_hwaddr(info, addr);
    return h && qemu_plugin_hwaddr_is_io(h);
}

static uint64_t mem_value(qemu_plugin_meminfo_t info)
{
    qemu_plugin_mem_value v = qemu_plugin_mem_get_value(info);

    switch (v.type) {
    case QEMU_PLUGIN_MEM_VALUE_U8: return v.data.u8;
    case QEMU_PLUGIN_MEM_VALUE_U16: return v.data.u16;
    case QEMU_PLUGIN_MEM_VALUE_U32: return v.data.u32;
    case QEMU_PLUGIN_MEM_VALUE_U64: return v.data.u64;
    case QEMU_PLUGIN_MEM_VALUE_U128: return v.data.u128.low;
    default: return 0;
    }
}
#endif

static void mem_cb(unsigned int vcpu_index, qemu_plugin_meminfo_t info,
                   uint64_t vaddr, void *udata)
{
    /* udata != 0: the instruction's rule models load/store wait states. */
    const bool is_mem_rule = (uintptr_t)udata != 0;
    const WaitRegion *r = is_mem_rule ? find_region(vaddr) : NULL;
    uint64_t cost = 0;

    if (r && r->data_ws) {
        cost = r->data_ws;
        add_cycles(cost);
    }
    if (vaddr == marker_addr && qemu_plugin_mem_is_store(info)) {
        qemu_plugin_mem_value v = qemu_plugin_mem_get_value(info);
        g_autofree gchar *s = g_strdup_printf("MARK %" PRIu32 " %" PRIu64 "\n",
                                              v.data.u32, cur_cycles());
        qemu_plugin_outs(s);
        push_time();
        if (v.data.u32 == 0xffffffffu) {
            time_frozen = true;
        }
    }
#ifdef HAVE_SILKIT
    if (silkit_bridge && forward_access(vaddr, info)) {
        SilKitTx tx;

        memset(&tx, 0, sizeof(tx));
        tx.version = SILKIT_WIRE_VERSION;
        tx.flags = qemu_plugin_mem_is_store(info) ? SILKIT_TX_WRITE : 0;
        tx.seq = ++io_seq;
        tx.cycle = cur_cycles();
        tx.ns = cycle_to_ns(tx.cycle);
        tx.addr = vaddr;
        tx.size = 1u << qemu_plugin_mem_size_shift(info);
        tx.data = qemu_plugin_mem_is_store(info) ? mem_value(info) : 0;
        tx.cost_cycles = cost;
        tx.hz = hz;
        silkit_bridge_publish(silkit_bridge, &tx);
    }
#endif
}

static void vcpu_init(unsigned int cpu_index, void *udata)
{
    GArray *regs = qemu_plugin_get_registers();

    for (guint i = 0; regs && i < regs->len; i++) {
        qemu_plugin_reg_descriptor *d =
            &g_array_index(regs, qemu_plugin_reg_descriptor, i);
        g_ptr_array_add(regs_by_index, d->handle);
        g_hash_table_insert(regs_by_name, g_strdup(d->name), d->handle);
    }
    if (regs) {
        g_array_free(regs, TRUE);
    }
}

static const Rule *match_rule(uint32_t w, const char *mnemonic, const char *text)
{
    for (guint i = 0; i < rules->len; i++) {
        const Rule *r = g_ptr_array_index(rules, i);

        for (guint k = 0; k < r->mv->len; k++) {
            const MV *m = &g_array_index(r->mv, MV, k);
            if ((w & m->mask) == m->value) {
                return r;
            }
        }
        if (r->mn || r->tx) {
            bool ok = true;

            if (r->mn) {
                ok = mnemonic && g_regex_match(r->mn, mnemonic, 0, NULL);
            }
            if (ok && r->tx) {
                ok = text && g_regex_match(r->tx, text, 0, NULL);
            }
            if (ok) {
                return r;
            }
        }
    }
    return NULL;
}

static bool needs_disas(void)
{
    if (report || trace || pairs->len) {
        return true;
    }
    for (guint i = 0; i < rules->len; i++) {
        const Rule *r = g_ptr_array_index(rules, i);
        if (r->mn || r->tx || r->nk == N_LAST || r->nk == N_REGLIST) {
            return true;
        }
    }
    return false;
}

static bool parse_int_operand(const char *s, int64_t *out)
{
    char *end;

    *out = strtoll(s, &end, 0);
    return end != s && *end == '\0';
}

/* Number of registers in the "{...}" list of a disassembly string; "r4-r7" counts 4. */
static int count_reglist(const char *text)
{
    const char *open = strchr(text, '{');
    const char *close = open ? strchr(open, '}') : NULL;
    int count = 0;

    if (!open || !close) {
        return 0;
    }
    g_autofree char *list = g_strndup(open + 1, close - open - 1);
    g_auto(GStrv) items = g_strsplit(list, ",", -1);

    for (int i = 0; items[i]; i++) {
        char *dash = strchr(items[i], '-');
        g_strstrip(items[i]);
        if (!*items[i]) {
            continue;
        }
        if (dash) {
            int a = atoi(items[i] + 1), b = atoi(dash + 2);
            count += b >= a ? b - a + 1 : 1;
        } else {
            count++;
        }
    }
    return count;
}

/* First operand of a disassembly string, e.g. "ldr r0, [r1]" -> "r0". */
static char *first_operand(const char *text)
{
    const char *p = text;
    size_t len;

    while (isspace((unsigned char)*p)) {
        p++;
    }
    p += strcspn(p, " \t");
    while (isspace((unsigned char)*p)) {
        p++;
    }
    len = strcspn(p, ",");
    return g_ascii_strdown(g_strstrip(g_strndup(p, len)), -1);
}

/* Does the address part "[...]" of the disassembly use register `reg`? */
static bool address_uses(const char *text, const char *reg)
{
    const char *open = strchr(text, '[');
    const char *close = open ? strchr(open, ']') : NULL;
    bool used = false;

    if (!open || !close || !reg) {
        return false;
    }
    g_autofree char *inside = g_strndup(open + 1, close - open - 1);
    g_auto(GStrv) items = g_strsplit(inside, ",", -1);

    for (int i = 0; items[i]; i++) {
        g_autofree char *tok = g_ascii_strdown(g_strstrip(items[i]), -1);
        if (!strcmp(tok, reg)) {
            used = true;
        }
    }
    return used;
}

static bool in_list(GPtrArray *list, const Rule *r)
{
    for (guint i = 0; i < list->len; i++) {
        if (g_ptr_array_index(list, i) == r) {
            return true;
        }
    }
    return false;
}

static const Pair *match_pair(const Rule *prev, const Rule *rule,
                              const char *prev_dest, const char *text)
{
    if (!prev || !rule) {
        return NULL;
    }
    for (guint i = 0; i < pairs->len; i++) {
        const Pair *p = g_ptr_array_index(pairs, i);
        if (in_list(p->prev, prev) && in_list(p->next, rule) &&
            !(p->independent && text && address_uses(text, prev_dest))) {
            return p;
        }
    }
    return NULL;
}

static void vcpu_tb_trans(struct qemu_plugin_tb *tb, void *udata)
{
    size_t n = qemu_plugin_tb_n_insns(tb);
    bool disas = needs_disas();
    const Rule *prev_rule = NULL;
    char *prev_dest = NULL;

    qemu_plugin_register_vcpu_tb_exec_cb(
        tb, tb_start_cb, QEMU_PLUGIN_CB_NO_REGS,
        (void *)(uintptr_t)qemu_plugin_tb_vaddr(tb));

    for (size_t i = 0; i < n; i++) {
        struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
        uint32_t w = 0;
        uint64_t pc = qemu_plugin_insn_vaddr(insn);
        size_t sz = qemu_plugin_insn_size(insn);
        g_autofree char *text = disas ? qemu_plugin_insn_disas(insn) : NULL;
        g_autofree char *mnemonic = NULL;
        const Rule *rule;
        uint64_t cost = default_cycles;
        bool dynamic = false;
        int64_t trace_n = -2;
        struct qemu_plugin_register *dreg = NULL;
        const WaitRegion *wr;
        const Pair *pair;

        qemu_plugin_insn_data(insn, &w, sz < 4 ? sz : 4);
        if (text) {
            const char *s = text;
            while (isspace((unsigned char)*s)) {
                s++;
            }
            mnemonic = g_strndup(s, strcspn(s, " \t"));
        }

        rule = match_rule(w, mnemonic, text);
        if (rule) {
            int64_t nval = 0;
            bool have_n = false;

            if (rule->nk == N_IMM) {
                nval = (w >> rule->lsb) & ((1u << rule->width) - 1);
                have_n = true;
            } else if (rule->nk == N_REG) {
                uint32_t idx = (w >> rule->lsb) & ((1u << rule->width) - 1);
                if (idx < regs_by_index->len) {
                    dreg = g_ptr_array_index(regs_by_index, idx);
                }
                dynamic = true;
            } else if (rule->nk == N_REGLIST && text) {
                nval = count_reglist(text);
                have_n = true;
            } else if (rule->nk == N_LAST && text) {
                const char *p = strrchr(text, ',');
                if (p) {
                    p++;
                } else {
                    p = strrchr(text, ' ');
                    p = p ? p + 1 : text;
                }
                g_autofree char *op = g_strstrip(g_strdup(p));
                if (parse_int_operand(op, &nval)) {
                    have_n = true;
                } else {
                    dreg = g_hash_table_lookup(regs_by_name, op);
                    dynamic = dreg != NULL;
                }
            }
            cost = dynamic ? 0 : (uint64_t)eval(rule->cycles, have_n ? nval : 0);
            trace_n = have_n ? nval : -1;
        }

        pair = match_pair(prev_rule, rule, prev_dest, text);
        if (pair && !dynamic) {
            cost = cost > pair->discount ? cost - pair->discount : 0;
        }
        prev_rule = rule;
        g_free(prev_dest);
        prev_dest = text ? first_operand(text) : NULL;

        wr = find_region(pc);
        if (wr) {
            cost += wr->fetch_ws;
        }

        if (trace) {
            fprintf(stderr, "TRANS 0x%" PRIx64 " %-28s rule=%s cost=%" PRIu64 "%s n=%" PRId64 "%s\n",
                    pc, text ? text : "?", rule ? rule->name : "<default>",
                    cost, dynamic ? " (dynamic)" : "", trace_n,
                    pair ? " (paired)" : "");
        }

        qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(
            insn, QEMU_PLUGIN_INLINE_ADD_U64, cycles_u64, cost);
        qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(
            insn, QEMU_PLUGIN_INLINE_ADD_U64, insns_u64, 1);

        /*
         * A memory callback is needed for rules that model wait states and,
         * when SIL Kit is active, for every instruction (only instructions
         * that really access memory invoke it). udata != 0 marks a mem rule.
         */
#ifdef HAVE_SILKIT
        if (silkit_bridge) {
            qemu_plugin_register_vcpu_mem_cb(
                insn, mem_cb, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW,
                (void *)(uintptr_t)(rule && rule->mem ? 1 : 0));
        } else
#endif
        if (rule && rule->mem) {
            qemu_plugin_register_vcpu_mem_cb(
                insn, mem_cb, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW,
                (void *)(uintptr_t)1);
        }

        if (!rule) {
            if (report) {
                qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(
                    insn, QEMU_PLUGIN_INLINE_ADD_U64, default_hits, 1);
                g_hash_table_add(unmatched,
                                 g_strdup(mnemonic ? mnemonic : "<opcode>"));
            }
            continue;
        }
        if (report) {
            qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(
                insn, QEMU_PLUGIN_INLINE_ADD_U64, rule->hits, 1);
        }
        if (dynamic) {
            DynData *d = g_new0(DynData, 1);
            d->rule = rule;
            d->reg = dreg;
            qemu_plugin_register_vcpu_insn_exec_cb(
                insn, dyn_cb, QEMU_PLUGIN_CB_R_REGS, d);
        }
        if (rule->branch) {
            BranchData *b = g_new0(BranchData, 1);
            b->fallthrough = pc + sz;
            b->taken_extra = (uint64_t)eval(rule->taken_expr, 0);
            qemu_plugin_register_vcpu_insn_exec_cb(
                insn, branch_cb, QEMU_PLUGIN_CB_NO_REGS, b);
        }
    }
    g_free(prev_dest);
}

static void plugin_exit(void *udata)
{
    g_autofree gchar *s = g_strdup_printf(
        "CYCLES total=%" PRIu64 " insns=%" PRIu64 " time_ns=%.0f\n",
        cur_cycles(), qemu_plugin_u64_sum(insns_u64),
        (double)cur_cycles() * 1e9 / (double)hz);
    qemu_plugin_outs(s);

    if (report) {
        for (guint i = 0; i < rules->len; i++) {
            const Rule *r = g_ptr_array_index(rules, i);
            g_autofree gchar *l = g_strdup_printf(
                "RULE %s %" PRIu64 "\n", r->name, qemu_plugin_u64_sum(r->hits));
            qemu_plugin_outs(l);
        }
        g_autofree gchar *l = g_strdup_printf(
            "RULE <default> %" PRIu64 "\n", qemu_plugin_u64_sum(default_hits));
        qemu_plugin_outs(l);

        GHashTableIter it;
        gpointer k;
        g_hash_table_iter_init(&it, unmatched);
        while (g_hash_table_iter_next(&it, &k, NULL)) {
            g_autofree gchar *u = g_strdup_printf("UNMATCHED %s\n", (char *)k);
            qemu_plugin_outs(u);
        }
    }
#ifdef HAVE_SILKIT
    if (silkit_bridge) {
        SilKitTx tx;

        memset(&tx, 0, sizeof(tx));
        tx.version = SILKIT_WIRE_VERSION;
        tx.flags = SILKIT_TX_END;
        tx.seq = ++io_seq;
        tx.cycle = cur_cycles();
        tx.ns = cycle_to_ns(tx.cycle);
        tx.hz = hz;
        silkit_bridge_publish(silkit_bridge, &tx);
        /*
         * The response to END is sent after the model processed every earlier
         * transaction, so waiting for it drains the pipeline before shutdown.
         */
        if (silkit_bridge_wait(silkit_bridge, tx.seq, 3000) != 0) {
            fprintf(stderr, "cyclemodel: SIL Kit end-of-run response timed out\n");
        }
        silkit_bridge_destroy(silkit_bridge);
        silkit_bridge = NULL;
    }
#endif
}

static uint64_t parse_scaled(const char *s)
{
    char *end = NULL;
    uint64_t v = g_ascii_strtoull(s, &end, 0);

    if (end && *end) {
        switch (g_ascii_tolower(*end)) {
        case 'k': v *= 1000ULL; break;
        case 'm': v *= 1000000ULL; break;
        case 'g': v *= 1000000000ULL; break;
        }
    }
    return v;
}

/* ---- timing file loader ---- */

static const Rule *rule_by_name(const char *name)
{
    for (guint i = 0; i < rules->len; i++) {
        const Rule *r = g_ptr_array_index(rules, i);
        if (!strcmp(r->name, name)) {
            return r;
        }
    }
    return NULL;
}

static bool resolve_pairs(const char *path)
{
    for (guint i = 0; i < pairs->len; i++) {
        Pair *p = g_ptr_array_index(pairs, i);
        for (int side = 0; side < 2; side++) {
            GPtrArray *names = side ? p->next_names : p->prev_names;
            GPtrArray *out = side ? p->next : p->prev;
            for (guint k = 0; k < names->len; k++) {
                const Rule *r = rule_by_name(g_ptr_array_index(names, k));
                if (!r) {
                    fprintf(stderr, "cyclemodel: %s: pair '%s' refers to unknown rule '%s'\n",
                            path, p->name, (char *)g_ptr_array_index(names, k));
                    return false;
                }
                g_ptr_array_add(out, (gpointer)r);
            }
        }
    }
    return true;
}

static bool load_model(const char *path)
{
    g_autofree gchar *content = NULL;
    g_auto(GStrv) lines = NULL;
    Rule *cur = NULL;
    Pair *cur_pair = NULL;

    if (!g_file_get_contents(path, &content, NULL, NULL)) {
        fprintf(stderr, "cyclemodel: cannot read model %s\n", path);
        return false;
    }
    lines = g_strsplit(content, "\n", -1);

    for (int ln = 0; lines[ln]; ln++) {
        g_autofree gchar *line = g_strdup(lines[ln]);
        char *hash = strchr(line, '#');
        char *kw, *rest;

        if (hash) {
            *hash = '\0';
        }
        g_strstrip(line);
        if (!*line) {
            continue;
        }
        kw = line;
        rest = line + strcspn(line, " \t");
        if (*rest) {
            *rest++ = '\0';
            while (isspace((unsigned char)*rest)) {
                rest++;
            }
        }

        if (!strcmp(kw, "hz")) {
            if (!hz_from_cli) {
                hz = parse_scaled(rest);
            }
        } else if (!strcmp(kw, "default")) {
            default_cycles = g_ascii_strtoull(rest, NULL, 0);
        } else if (!strcmp(kw, "wait")) {
            WaitRegion r;
            if (sscanf(rest, "%" SCNi64 " %" SCNi64 " %u %u", (int64_t *)&r.base,
                       (int64_t *)&r.size, &r.fetch_ws, &r.data_ws) != 4) {
                goto bad;
            }
            g_array_append_val(regions, r);
        } else if (!strcmp(kw, "param")) {
            char name[64];
            Param pm;
            if (sscanf(rest, "%63s %" SCNi64 " %" SCNi64, name, &pm.lo, &pm.hi) != 3 ||
                pm.lo > pm.hi) {
                goto bad;
            }
            pm.name = g_strdup(name);
            g_array_append_val(params, pm);
        } else if (!strcmp(kw, "pair")) {
            cur_pair = g_new0(Pair, 1);
            cur_pair->name = g_strdup(rest);
            cur_pair->prev_names = g_ptr_array_new();
            cur_pair->next_names = g_ptr_array_new();
            cur_pair->prev = g_ptr_array_new();
            cur_pair->next = g_ptr_array_new();
        } else if (cur_pair && (!strcmp(kw, "prev") || !strcmp(kw, "next"))) {
            g_auto(GStrv) names = g_strsplit_set(rest, " \t", -1);
            for (int k = 0; names[k]; k++) {
                if (*names[k]) {
                    g_ptr_array_add(!strcmp(kw, "prev") ? cur_pair->prev_names
                                                        : cur_pair->next_names,
                                    g_strdup(names[k]));
                }
            }
        } else if (cur_pair && !strcmp(kw, "discount")) {
            cur_pair->discount = g_ascii_strtoull(rest, NULL, 0);
        } else if (cur_pair && !strcmp(kw, "independent")) {
            cur_pair->independent = true;
        } else if (!strcmp(kw, "rule")) {
            cur = g_new0(Rule, 1);
            cur->name = g_strdup(rest);
            cur->mv = g_array_new(FALSE, TRUE, sizeof(MV));
            cur->cycles = mk('c', default_cycles, NULL, NULL);
        } else if (!strcmp(kw, "end")) {
            if (cur_pair) {
                g_ptr_array_add(pairs, cur_pair);
                cur_pair = NULL;
            } else if (cur) {
                g_ptr_array_add(rules, cur);
                cur = NULL;
            } else {
                goto bad;
            }
        } else if (cur && !strcmp(kw, "mv")) {
            int64_t a, b;
            MV m;
            if (sscanf(rest, "%" SCNi64 " %" SCNi64, &a, &b) != 2) {
                goto bad;
            }
            m.mask = (uint32_t)a;
            m.value = (uint32_t)b;
            g_array_append_val(cur->mv, m);
        } else if (cur && !strcmp(kw, "mn")) {
            GError *err = NULL;
            cur->mn = g_regex_new(rest, 0, 0, &err);
            if (!cur->mn) {
                fprintf(stderr, "cyclemodel: bad regex '%s': %s\n", rest, err->message);
                return false;
            }
        } else if (cur && !strcmp(kw, "tx")) {
            GError *err = NULL;
            cur->tx = g_regex_new(rest, 0, 0, &err);
            if (!cur->tx) {
                fprintf(stderr, "cyclemodel: bad regex '%s': %s\n", rest, err->message);
                return false;
            }
        } else if (cur && !strcmp(kw, "cycles")) {
            Parser ps = { rest, false };
            Node *e = parse_expr(&ps, 0);
            skip_ws(&ps);
            if (ps.err || *ps.p) {
                goto bad;
            }
            cur->cycles = e;
        } else if (cur && !strcmp(kw, "n")) {
            char what[8];
            if (!strcmp(rest, "last")) {
                cur->nk = N_LAST;
            } else if (!strcmp(rest, "reglist")) {
                cur->nk = N_REGLIST;
            } else if (sscanf(rest, "%7s %d %d", what, &cur->lsb, &cur->width) == 3 &&
                       (!strcmp(what, "imm") || !strcmp(what, "reg")) &&
                       cur->width > 0 && cur->width < 32) {
                cur->nk = !strcmp(what, "imm") ? N_IMM : N_REG;
            } else {
                goto bad;
            }
        } else if (cur && !strcmp(kw, "branch")) {
            Parser ps = { rest, false };
            cur->branch = true;
            cur->taken_expr = parse_expr(&ps, 0);
            skip_ws(&ps);
            if (ps.err || *ps.p) {
                goto bad;
            }
        } else if (cur && !strcmp(kw, "mem")) {
            cur->mem = true;
        } else {
            goto bad;
        }
        continue;
    bad:
        fprintf(stderr, "cyclemodel: %s:%d: cannot parse '%s'\n", path, ln + 1, lines[ln]);
        return false;
    }
    return !cur && !cur_pair && resolve_pairs(path);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,
                                           const qemu_info_t *info,
                                           int argc, char **argv)
{
    const char *model = NULL;
    GArray *cli_regions = g_array_new(FALSE, TRUE, sizeof(WaitRegion));

    rules = g_ptr_array_new();
    pairs = g_ptr_array_new();
    params = g_array_new(FALSE, TRUE, sizeof(Param));
    regions = g_array_new(FALSE, TRUE, sizeof(WaitRegion));
#ifdef HAVE_SILKIT
    io_regions = g_array_new(FALSE, TRUE, sizeof(WaitRegion));
#endif
    regbuf = g_byte_array_new();
    regs_by_index = g_ptr_array_new();
    regs_by_name = g_hash_table_new(g_str_hash, g_str_equal);

    for (int i = 0; i < argc; i++) {
        g_auto(GStrv) kv = g_strsplit(argv[i], "=", 2);

        if (!g_strcmp0(kv[0], "model") && kv[1]) {
            model = g_strdup(kv[1]);
        } else if (!g_strcmp0(kv[0], "hz") && kv[1]) {
            hz = parse_scaled(kv[1]);
            hz_from_cli = true;
        } else if (!g_strcmp0(kv[0], "quantum") && kv[1]) {
            quantum = g_ascii_strtoull(kv[1], NULL, 0);
        } else if (!g_strcmp0(kv[0], "marker") && kv[1]) {
            marker_addr = g_ascii_strtoull(kv[1], NULL, 0);
        } else if (!g_strcmp0(kv[0], "timectl") && kv[1]) {
            timectl = !g_strcmp0(kv[1], "on");
        } else if (!g_strcmp0(kv[0], "bound") && kv[1]) {
            if (!g_strcmp0(kv[1], "min")) {
                bound = BOUND_MIN;
            } else if (!g_strcmp0(kv[1], "mid")) {
                bound = BOUND_MID;
            } else if (!g_strcmp0(kv[1], "max")) {
                bound = BOUND_MAX;
            } else {
                fprintf(stderr, "bound=min|mid|max expected\n");
                return -1;
            }
        } else if (!g_strcmp0(kv[0], "trace") && kv[1]) {
            trace = !g_strcmp0(kv[1], "on");
        } else if (!g_strcmp0(kv[0], "report") && kv[1]) {
            report = !g_strcmp0(kv[1], "on");
        } else if (!g_strcmp0(kv[0], "silkit") && kv[1]) {
            silkit_name = g_strdup(kv[1]);
        } else if (!g_strcmp0(kv[0], "silkit-uri") && kv[1]) {
            silkit_uri = g_strdup(kv[1]);
        } else if (!g_strcmp0(kv[0], "silkit-topic") && kv[1]) {
            silkit_prefix = g_strdup(kv[1]);
        } else if (!g_strcmp0(kv[0], "silkit-log") && kv[1]) {
            silkit_log = g_strdup(kv[1]);
        } else if (!g_strcmp0(kv[0], "io") && kv[1]) {
#ifdef HAVE_SILKIT
            g_auto(GStrv) f = g_strsplit(kv[1], ":", 2);
            WaitRegion r;
            if (g_strv_length(f) != 2) {
                fprintf(stderr, "io=<base>:<size> expected\n");
                return -1;
            }
            r.base = g_ascii_strtoull(f[0], NULL, 0);
            r.size = g_ascii_strtoull(f[1], NULL, 0);
            r.fetch_ws = 0;
            r.data_ws = 0;
            g_array_append_val(io_regions, r);
#else
            fprintf(stderr, "cyclemodel: built without SIL Kit support\n");
            return -1;
#endif
        } else if (!g_strcmp0(kv[0], "wait") && kv[1]) {
            g_auto(GStrv) f = g_strsplit(kv[1], ":", 4);
            WaitRegion r;
            if (g_strv_length(f) != 4) {
                fprintf(stderr, "wait=<base>:<size>:<fetch>:<data> expected\n");
                return -1;
            }
            r.base = g_ascii_strtoull(f[0], NULL, 0);
            r.size = g_ascii_strtoull(f[1], NULL, 0);
            r.fetch_ws = g_ascii_strtoull(f[2], NULL, 0);
            r.data_ws = g_ascii_strtoull(f[3], NULL, 0);
            g_array_append_val(cli_regions, r);
        } else {
            fprintf(stderr, "cyclemodel: bad option %s\n", argv[i]);
            return -1;
        }
    }

    if (!model) {
        fprintf(stderr, "cyclemodel: model=<file.tm> is required\n");
        return -1;
    }
    if (!load_model(model)) {
        return -1;
    }
#ifdef HAVE_SILKIT
    if (silkit_name) {
        if (!silkit_uri) {
            silkit_uri = g_strdup("silkit://localhost:8501");
        }
        if (!silkit_prefix) {
            silkit_prefix = g_strdup("cyclemodel");
        }
        silkit_bridge = silkit_bridge_create(silkit_name, silkit_uri,
                                             silkit_prefix, silkit_log);
        if (!silkit_bridge) {
            fprintf(stderr, "cyclemodel: cannot create SIL Kit participant '%s'\n",
                    silkit_name);
            return -1;
        }
    }
#else
    if (silkit_name || silkit_uri || silkit_prefix || silkit_log) {
        fprintf(stderr, "cyclemodel: built without SIL Kit support\n");
        return -1;
    }
#endif
    /* Command-line regions are searched first, so they override the model's. */
    g_array_prepend_vals(regions, cli_regions->data, cli_regions->len);

    vcpus = qemu_plugin_scoreboard_new(sizeof(vCPUCount));
    cycles_u64 = qemu_plugin_scoreboard_u64_in_struct(vcpus, vCPUCount, cycles);
    insns_u64 = qemu_plugin_scoreboard_u64_in_struct(vcpus, vCPUCount, insns);

    unmatched = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    default_hits_sb = qemu_plugin_scoreboard_new(sizeof(uint64_t));
    default_hits = qemu_plugin_scoreboard_u64(default_hits_sb);
    for (guint i = 0; i < rules->len; i++) {
        Rule *r = g_ptr_array_index(rules, i);
        r->hits_sb = qemu_plugin_scoreboard_new(sizeof(uint64_t));
        r->hits = qemu_plugin_scoreboard_u64(r->hits_sb);
    }

    if (timectl) {
        time_handle = qemu_plugin_request_time_control();
        if (!time_handle) {
            fprintf(stderr, "cyclemodel: time control not available\n");
            return -1;
        }
    }

    qemu_plugin_register_vcpu_init_cb(id, vcpu_init, NULL);
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans, NULL);
    qemu_plugin_register_atexit_cb(id, plugin_exit, NULL);
    return 0;
}
