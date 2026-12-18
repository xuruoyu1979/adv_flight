#!/usr/bin/env python3
"""Transpile the event-cifa scripts into plain C++ functions (adv_kys).

Usage: cifa2cpp.py <script_dir> <out.cpp> [--event-h Event.h]

Each `<name>.cifa` becomes `cifa_ev_<name>(Event* ev)` and a dispatcher
`bool cifaRunEventScript(int id)` is emitted.  Calling the Event methods
directly avoids the cifa interpreter (and its ~100 KB compile-time memory).

The supported language subset is what the 4in1 scripts use:
  - function calls (Event methods + a few built-ins)
  - if / else with { } blocks
  - variable assignment, integer/float arithmetic, string concatenation
  - array literals and indexing (692.cifa)
"""
import sys, os, re, glob

# ---- function table --------------------------------------------------------
SPECIAL = {
    # name (lowercase) : kind
    'talk': 'talk', 'newtalk': 'talk',
    'exit': 'exit', 'random': 'random', 'floor': 'floor',
    'to_string': 'to_string', 'getitemcountinbag': 'getitemcountinbag',
    'print': 'print', 'autosave': 'autosave',
}

def load_event_funcs(hpath):
    """Parse Event.h for method declarations: name -> (ret, [arg types])."""
    src = open(hpath, encoding='utf-8', errors='ignore').read()
    funcs = {}
    for m in re.finditer(r'^\s+(?:static\s+)?([\w:<>]+)\s+(\w+)\s*\(([^;()]*)\)\s*;', src, re.M):
        ret, name, args = m.group(1), m.group(2), m.group(3).strip()
        types = []
        if args and args != 'void':
            for a in args.split(','):
                a = a.strip()
                a = re.sub(r'=.*$', '', a).strip()
                # "const std::string& talk_content" -> "string"
                t = 'string' if 'string' in a else ('bool' if a.startswith('bool') else ('double' if 'double' in a or 'float' in a else 'int'))
                types.append(t)
        funcs[name.lower()] = (ret, types, name)
    return funcs

# ---- lexer -----------------------------------------------------------------
TOKEN_RE = re.compile(r'''
    (?P<ws>\s+)
  | (?P<comment>//[^\n]*|/\*.*?\*/)
  | (?P<string>"(?:[^"\\]|\\.)*")
  | (?P<num>\d+\.\d*|\.\d+|\d+)
  | (?P<ident>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<op>==|!=|<=|>=|&&|\|\||[+\-*/%<>=!(){}\[\],;])
''', re.X | re.S)

def tokenize(text):
    toks = []
    pos = 0
    while pos < len(text):
        m = TOKEN_RE.match(text, pos)
        if not m:
            raise SyntaxError('bad char at %d: %r' % (pos, text[pos:pos+20]))
        pos = m.end()
        if m.lastgroup in ('ws', 'comment'):
            continue
        toks.append((m.lastgroup, m.group(0)))
    toks.append(('eof', ''))
    return toks

class Parser:
    def __init__(self, toks):
        self.t = toks
        self.i = 0
    def peek(self, k=0):
        return self.t[self.i + k][1] if self.i + k < len(self.t) else ''
    def kind(self, k=0):
        return self.t[self.i + k][0] if self.i + k < len(self.t) else 'eof'
    def next(self):
        tok = self.t[self.i]; self.i += 1; return tok
    def expect(self, v):
        k, val = self.next()
        if val != v:
            raise SyntaxError('expected %r got %r' % (v, val))
    def skip_semi(self):
        # allow optional semicolons / stray ones
        while self.peek() == ';' and self.peek(1) == ';':
            self.next()

    def program(self):
        stmts = []
        while self.kind() != 'eof':
            if self.peek() == ';':
                self.next(); continue
            stmts.append(self.stmt())
        return stmts

    def block(self):
        self.expect('{')
        stmts = []
        while self.peek() != '}':
            if self.kind() == 'eof': raise SyntaxError('unterminated block')
            if self.peek() == ';': self.next(); continue
            stmts.append(self.stmt())
        self.expect('}')
        return ('block', stmts)

    def stmt(self):
        v = self.peek()
        if v == '{':
            return self.block()
        if v == 'if':
            self.next(); self.expect('(')
            cond = self.expr()
            self.expect(')')
            then = self.stmt()
            els = None
            if self.peek() == 'else':
                self.next(); els = self.stmt()
            return ('if', cond, then, els)
        # assignment / expression statement
        e = self.expr()
        if self.peek() == '=':
            self.next()
            rhs = self.expr()
            e = ('bin', '=', e, rhs)
        if self.peek() == ';':
            self.next()
        return ('expr', e)

    def expr(self):
        return self.binary(0)

    PREC = [('||',), ('&&',), ('==', '!='), ('<', '>', '<=', '>='), ('+', '-'), ('*', '/', '%')]
    def binary(self, level):
        if level >= len(self.PREC):
            return self.unary()
        left = self.binary(level + 1)
        while self.peek() in self.PREC[level]:
            op = self.next()[1]
            right = self.binary(level + 1)
            left = ('bin', op, left, right)
        return left

    def unary(self):
        if self.peek() in ('!', '-'):
            op = self.next()[1]
            return ('un', op, self.unary())
        return self.postfix()

    def postfix(self):
        e = self.primary()
        while self.peek() == '[':
            self.next()
            idx = self.expr()
            self.expect(']')
            e = ('index', e, idx)
        return e

    def primary(self):
        k, v = self.next()
        if k == 'num':
            return ('num', float(v) if '.' in v else int(v))
        if k == 'string':
            return ('str', bytes(v[1:-1], 'utf-8').decode('unicode_escape') if '\\' in v else v[1:-1])
        if k == 'ident':
            if self.peek() == '(':
                self.next()
                args = []
                if self.peek() != ')':
                    while True:
                        args.append(self.expr())
                        if self.peek() == ',':
                            self.next(); continue
                        break
                self.expect(')')
                return ('call', v, args)
            return ('var', v)
        if v == '(':
            e = self.expr()
            self.expect(')')
            return e
        if v == '{':
            items = []
            if self.peek() != '}':
                while True:
                    items.append(self.expr())
                    if self.peek() == ',':
                        self.next(); continue
                    break
            self.expect('}')
            return ('array', items)
        raise SyntaxError('unexpected token %r' % (v,))

# ---- code generator ---------------------------------------------------------
class Gen:
    def __init__(self, funcs):
        self.funcs = funcs
        self.indent = 0
        self.lines = []
        self.vars = {}   # name -> C++ type

    def out(self, s):
        self.lines.append('    ' * self.indent + s)

    def esc(self, s):
        return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'

    def emit_stmts(self, stmts, ret=False):
        for st in stmts:
            self.emit_stmt(st, ret)

    def emit_stmt(self, st, ret=False):
        if st[0] == 'block':
            self.indent += 1
            self.emit_stmts(st[1], ret)
            self.indent -= 1
        elif st[0] == 'if':
            _, cond, then, els = st
            ctxt, ctype = self.emit_expr(cond)
            self.out('if (%s)' % ctxt)
            self.emit_block_or_stmt(then, ret)
            if els is not None:
                self.out('else')
                self.emit_block_or_stmt(els, ret)
        else:
            e = st[1]
            self.emit_expr_stmt(e, ret)

    def emit_block_or_stmt(self, st, ret=False):
        if st[0] == 'block':
            self.out('{')
            self.indent += 1
            self.emit_stmts(st[1], ret)
            self.indent -= 1
            self.out('}')
        else:
            self.indent += 1
            self.emit_stmt(st, ret)
            self.indent -= 1

    def emit_expr_stmt(self, e, ret=False):
        if e[0] == 'call' and e[1].lower() == 'exit':
            self.out('return;')
            return
        # assignment: ('bin','=', ('var',name), rhs)
        if e[0] == 'bin' and e[1] == '=':
            name = e[2][1]
            rt, rtype = self.emit_expr(e[3])
            if name not in self.vars:
                t = {'int': 'int', 'float': 'double', 'string': 'std::string', 'array': 'std::vector<int>'}[rtype]
                self.vars[name] = t
                self.out('%s %s = %s;' % (t, name, rt))
            else:
                self.out('%s = %s;' % (name, rt))
            return
        code, t = self.emit_expr(e)
        if code:
            self.out('%s;' % code)

    def emit_expr(self, e):
        """return (code, type) where type in int/float/string/bool/array"""
        k = e[0]
        if k == 'num':
            v = e[1]
            if isinstance(v, int): return (str(v), 'int')
            return (repr(v), 'float')
        if k == 'str':
            return (self.esc(e[1]), 'string')
        if k == 'var':
            n = e[1]
            t = self.vars.get(n)
            if t is None:
                return (n, 'int')   # unknown: treat as int/string? won't happen in this data
            return (n, {'int':'int','double':'float','std::string':'string','std::vector<int>':'array'}[t])
        if k == 'array':
            items = [self.cast(self.emit_expr(x), 'int') for x in e[1]]
            return ('std::vector<int>{' + ', '.join(i[0] for i in items) + '}', 'array')
        if k == 'index':
            base, bt = self.emit_expr(e[1])
            idx, it = self.emit_expr(e[2])
            return ('%s[(int)%s]' % (base, idx), 'int')
        if k == 'un':
            op = e[1]
            c, t = self.emit_expr(e[2])
            if op == '!':
                return ('(!(%s))' % c, 'bool')
            return ('(-(%s))' % c, 'float' if t == 'float' else 'int')
        if k == 'bin':
            op = e[1]
            lc, lt = self.emit_expr(e[2])
            rc, rt = self.emit_expr(e[3])
            if op in ('+',) and (lt == 'string' or rt == 'string'):
                return ('(%s + %s)' % (lc, rc), 'string')
            if op in ('<', '>', '<=', '>=', '==', '!='):
                return ('((%s) %s (%s))' % (lc, op, rc), 'bool')
            t = 'float' if 'float' in (lt, rt) else 'int'
            if op == '/' and t == 'int':
                # cifa numbers are double: keep floating division semantics
                return ('((double)(%s) / (double)(%s))' % (lc, rc), 'float')
            return ('((%s) %s (%s))' % (lc, op, rc), t)
        if k == 'call':
            return self.emit_call(e[1], e[2])
        raise NotImplementedError(e)

    def cast(self, ct, want):
        c, t = ct
        if t == want: return (c, t)
        if want == 'int': return ('(%s)(%s)' % ('int', c), 'int')
        return (c, t)

    def emit_call(self, name, args):
        low = name.lower()
        if low == 'exit':
            return ('0', 'void')
        if low == 'talk' or low == 'newtalk':
            return self.emit_talk(args)
        if low in SPECIAL:
            sp = SPECIAL[low]
            ac = [self.emit_expr(a) for a in args]
            if sp == 'random':
                if len(ac) == 0: return ('((double)rand() / RAND_MAX)', 'float')
                if len(ac) == 1: return ('(((double)rand() / RAND_MAX) * (double)(%s))' % ac[0][0], 'float')
                return ('((double)(%s) + ((double)rand() / RAND_MAX) * ((double)(%s) - (double)(%s)))' % (ac[0][0], ac[1][0], ac[0][0]), 'float')
            if sp == 'floor':
                return ('std::floor((double)(%s))' % ac[0][0], 'float')
            if sp == 'to_string':
                c, t = ac[0] if ac else ('', 'int')
                if t == 'string': return (c, 'string')
                return ('std::string(%s ? "1" : "0")' % c if t == 'bool' else 'cifa_num_to_string((double)(%s))' % c, 'string')
            if sp == 'getitemcountinbag':
                return ('Save::getInstance()->getItemCountInBag((int)(%s))' % (ac[0][0] if ac else '0'), 'int')
            if sp == 'print':
                return ('', 'void')
            if sp == 'autosave':
                return ('Save::getInstance()->save(11)', 'void')
        fn = self.funcs.get(low)
        if fn is None:
            raise NotImplementedError('unknown function %r' % name)
        ret, types, cname = fn
        ac = [self.emit_expr(a) for a in args]
        cargs = []
        for i, t in enumerate(types):
            if i < len(ac):
                c, at = ac[i]
                if t == 'int':
                    cargs.append('(int)(%s)' % c if at not in ('int',) else c)
                elif t == 'string':
                    cargs.append(c)
                else:
                    cargs.append(c)
            else:
                cargs.append('-1')
        rtype = 'bool' if ret == 'bool' else ('void' if ret == 'void' else 'int')
        return ('ev->%s(%s)' % (cname, ', '.join(cargs)), rtype)

    def emit_talk(self, args):
        # newTalkFunc: string arg -> talk content, numeric args -> head/style/voice (default -1)
        strcode = None
        nums = []
        for a in args:
            c, t = self.emit_expr(a)
            if t == 'string':
                strcode = c if strcode is None else '(%s + %s)' % (strcode, c)
            else:
                nums.append('(int)(%s)' % c)
        while len(nums) < 3: nums.append('-1')
        if strcode is None: strcode = 'std::string()'
        return ('ev->newTalk(%s, %s, %s, %s)' % (strcode, nums[0], nums[1], nums[2]), 'void')

def transpile(name, text, funcs):
    toks = tokenize(text)
    p = Parser(toks)
    stmts = p.program()
    g = Gen(funcs)
    g.lines.append('static void cifa_ev_%s(Event* ev)' % name)
    g.lines.append('{')
    g.indent = 1
    g.emit_stmts(stmts, ret=True)
    g.lines.append('}')
    g.lines.append('')
    return g.lines

def main():
    sdir, out = sys.argv[1], sys.argv[2]
    hpath = sys.argv[3] if len(sys.argv) > 3 else os.path.join(os.path.dirname(__file__), '../kys_src/src/Event.h')
    funcs = load_event_funcs(hpath)
    files = sorted(glob.glob(os.path.join(sdir, '*.cifa')))
    lines = []
    lines.append('// Generated by tools/cifa2cpp.py - do not edit.')
    lines.append('#include "Event.h"')
    lines.append('#include "Save.h"')
    lines.append('#include <cmath>')
    lines.append('#include <cstdlib>')
    lines.append('#include <string>')
    lines.append('#include <vector>')
    lines.append('')
    lines.append('static std::string cifa_num_to_string(double v)')
    lines.append('{')
    lines.append('    if (v == (double)(long long)v) { return std::to_string((long long)v); }')
    lines.append('    return std::to_string(v);')
    lines.append('}')
    lines.append('')
    ids = []
    ok = 0
    errors = []
    for f in files:
        name = os.path.splitext(os.path.basename(f))[0]
        text = open(f, encoding='utf-8', errors='ignore').read()
        try:
            lines.extend(transpile(name, text, funcs))
            ids.append(name)
            ok += 1
        except Exception as e:
            errors.append((name, str(e)))
    lines.append('bool cifaRunEventScript(int id)')
    lines.append('{')
    lines.append('    Event* ev = Event::getInstance();')
    lines.append('    (void)ev;')
    lines.append('    switch (id)')
    lines.append('    {')
    for n in ids:
        lines.append('    case %s: cifa_ev_%s(ev); return true;' % (n, n))
    lines.append('    default: break;')
    lines.append('    }')
    lines.append('    return false;')
    lines.append('}')
    lines.append('')
    open(out, 'w', encoding='utf-8').write('\n'.join(lines))
    print('transpiled %d scripts (%d failed) -> %s' % (ok, len(errors), out))
    for n, e in errors[:30]:
        print('  FAIL', n, e)

if __name__ == '__main__':
    main()
