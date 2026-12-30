#-------------------------------------------------------------------------------------------------
# File:        Makefile
#
# Description: Host build and smoke test of qcir, the Q9 C-to-IR frontend.
# Owner:       afoe / cla
# Version:     0.49
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-11| 0.10| Initial version                                                          | afoe
# 26-11-29| 0.20| File header added                                                        | cla
# 26-11-30| 0.30| Smoke cases: ++/-- in the for init, "* const", static local array lists  | cla
# 26-12-06| 0.31| Smoke cases from the review of Q9-QCC #67: float ++/--, float argument   | cla
#         |     | classes, float subnormals, 64-bit long initializers                      |
# 26-12-07| 0.32| C99 inline and restrict smoke cases                                        | isa
# 26-12-07| 0.33| C99 __func__ function-name array smoke cases                               | lucy
# 26-12-07| 0.34| C99 _Bool size, normalization, promotion and stdbool preprocessing cases   | lucy
# 26-12-07| 0.35| C99 _Bool casts after unary minus, dereference and address expressions   | lucy
# 26-12-07| 0.36| C99 for-init declarations and block-scope smoke cases                   | lucy
# 26-12-07| 0.37| C99 flexible array member layout, access and diagnostics                | lucy
# 26-12-07| 0.38| C99 array designated initializers and trailing comma smoke cases        | gud
# 26-12-07| 0.39| C99 struct designated initializers (.field = val) smoke cases           | gud
# 26-12-07| 0.40| C99 compound literals ((type){ ... }) and &(type){ ... } smoke cases    | gud
# 26-12-08| 0.41| Compound literals: cast operand, double from int, bit field, union      | ada
# 26-12-08| 0.42| unsigned long long, optional int after short/long, CALLEXT width 8 for   | ada
#         |     | long long (smoke cases)                                                  |
# 26-12-08| 0.43| package 3 smoke cases: enums, constant and address initializers, arrays of| ada
#         |     | structures with GINITADDRAT; string in a global struct now accepted      |
# 26-12-08| 0.44| Review cases: local address initializers, last designator, double from   | ada
#         |     | an integer expression, k+nP addend, long long beyond 32 bits rejected    |
# 26-12-08| 0.45| KNOWN_BUGS 1, 2, 3, 10, 18, 21: comma statement, function pointer        | ada
#         |     | globals and fields, member of a parenthesized expression, offsetof,      |
#         |     | sizeof(const T)                                                          |
# 26-12-08| 0.46| Float suffix and leading dot, long strings, u[i][j], run-time compound   | ada
#         |     | literal items, unsigned int <-> double                                   |
# 26-12-17| 0.47| Prefix ++/-- through a pointer without parentheses: --*p as --(*p)       | cla
# 26-12-17| 0.48| Input file over 512 KB (growing buffer of Parsec) and --help             | cla
# 26-12-30| 0.49| UTF-8 text in string literals, local arrays without a size                | cla
#---------+-----+--------------------------------------------------------------------------+------
CC      ?= cc
CFLAGS  ?= -std=c89 -O2 -Wall -Wextra
BUILD   ?= build
TARGET  := $(BUILD)/qcir
SOURCE  := data/qcc_p.c

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(SOURCE)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $<

test: $(TARGET)
	@$(TARGET) 'int main(){ putint(42); }' > $(BUILD)/smoke.ir
	@test -s $(BUILD)/smoke.ir
	@grep -q '^FUNC main' $(BUILD)/smoke.ir
	@$(TARGET) 'int main(){ long x=42UL; return x; }' > $(BUILD)/integer-suffix.ir
	@grep -q '^PUSH 42$$' $(BUILD)/integer-suffix.ir
	@$(TARGET) 'typedef int Count; int main(){ Count x=3; return x; }' > $(BUILD)/typedef.ir
	@grep -q '^FUNC main' $(BUILD)/typedef.ir
	@$(TARGET) 'typedef struct { int x; } Point; int main(){ Point p; p.x=1; return p.x; }' > $(BUILD)/typedef-struct.ir
	@grep -q '^FUNC main' $(BUILD)/typedef-struct.ir
	@$(TARGET) 'enum Color { RED, GREEN, BLUE }; int main(){ enum Color c; c=GREEN; return c; }' > $(BUILD)/enum.ir
	@grep -q '^PUSH 1$$' $(BUILD)/enum.ir
	@$(TARGET) 'int main(){ return sizeof("abc"); }' > $(BUILD)/sizeof-string.ir
	@grep -q '^PUSH 4$$' $(BUILD)/sizeof-string.ir
	@! grep -q '^GARRAY ' $(BUILD)/sizeof-string.ir
	@$(TARGET) 'int main(){ return sizeof("ab" "c"); }' > $(BUILD)/sizeof-concat.ir
	@grep -q '^PUSH 4$$' $(BUILD)/sizeof-concat.ir
	@$(TARGET) 'int main(){ return sizeof("a\n"); }' > $(BUILD)/sizeof-escape.ir
	@grep -q '^PUSH 3$$' $(BUILD)/sizeof-escape.ir
	@$(TARGET) 'modul interrupt int f(int n, ...){ return n; } int main(){ return f(1,2); }' > $(BUILD)/func-attrs.ir
	@grep -q '^FUNC f 1 0 3$$' $(BUILD)/func-attrs.ir
	@grep -q '^FUNC main 0 0 0$$' $(BUILD)/func-attrs.ir
	@$(TARGET) 'int main(){ int i; i=5; for (i++; i < 7; ++i) putint(i); return 0; }' > $(BUILD)/for-init-incdec.ir
	@awk '/^DROP$$/{d=NR} /^LABEL L0$$/{if(d==NR-1)f=1} END{exit !f}' $(BUILD)/for-init-incdec.ir
	@grep -q '^OK$$' $(BUILD)/for-init-incdec.ir
	@$(TARGET) 'static const char* const g[2] = { "a", "b" }; char * const * pp; int main(){ char* const p = 0; return p == 0; }' > $(BUILD)/ptr-const.ir
	@grep -q '^GINITADDR g 1 __str1$$' $(BUILD)/ptr-const.ir
	@grep -q '^GLOBAL pp 0 p 0$$' $(BUILD)/ptr-const.ir
	@grep -q '^STOREP 0$$' $(BUILD)/ptr-const.ir
	@grep -q '^OK$$' $(BUILD)/ptr-const.ir
	@$(TARGET) 'inline int f(int x){ return x; } static inline int g(int x){ return f(x); } inline static int h(int x){ return g(x); } extern inline int e(int x); int main(){ return h(1); }' > $(BUILD)/inline.ir
	@grep -q '^FUNC f ' $(BUILD)/inline.ir
	@grep -q '^FUNC g ' $(BUILD)/inline.ir
	@grep -q '^FUNC h ' $(BUILD)/inline.ir
	@grep -q '^OK$$' $(BUILD)/inline.ir
	@$(TARGET) 'struct S{ int * restrict p; }; typedef int * restrict IntPtr; extern int f(int * restrict p); int use(int * restrict p){ return *p; } int main(){ int x=4; int * restrict p; int * const restrict q=&x; p=&x; *p=*q; return use(p); }' > $(BUILD)/restrict.ir
	@grep -q '^FUNC main ' $(BUILD)/restrict.ir
	@grep -q '^OK$$' $(BUILD)/restrict.ir
	@$(TARGET) 'int helper(){ return sizeof(__func__); } int main(){ putint(sizeof(__func__)); putint(helper()); }' > $(BUILD)/func-name-size.ir
	@grep -q '^PUSH 5$$' $(BUILD)/func-name-size.ir
	@grep -q '^PUSH 7$$' $(BUILD)/func-name-size.ir
	@grep -q '^OK$$' $(BUILD)/func-name-size.ir
	@$(TARGET) 'int len(const char *s){ int n=0; while(s[n]) n++; return n; } int main(){ const char *s=__func__; putint(__func__[0]); putint(s[3]); putint(len(__func__)); }' > $(BUILD)/func-name-access.ir
	@grep -q '^PUSHADDR G __str' $(BUILD)/func-name-access.ir
	@grep -q '^CALL len 1$$' $(BUILD)/func-name-access.ir
	@grep -q '^OK$$' $(BUILD)/func-name-access.ir
	@if $(TARGET) 'int main(){ const char *s=__func__; s[0]=97; }' > $(BUILD)/func-name-const.ir 2> $(BUILD)/func-name-const.err; then exit 1; fi
	@grep -q 'cannot assign through pointer to const' $(BUILD)/func-name-const.err
	@$(TARGET) 'int bar(){ putint(__func__[0]); return sizeof(__func__); } int foo(){ putint(__func__[0]); return bar(); } int main(){ putint(foo()); }' > $(BUILD)/func-name-multiple.ir
	@grep -q '^OK$$' $(BUILD)/func-name-multiple.ir
	@$(TARGET) '_Bool g=256; int main(){ _Bool b=2; putint(sizeof(_Bool)); putint(g); putint(b); putint((_Bool)256); putint(b+1); }' > $(BUILD)/bool.ir
	@grep -q '^PUSH 1$$' $(BUILD)/bool.ir
	@grep -q '^GLOBAL g 1 c 0$$' $(BUILD)/bool.ir
	@grep -q '^STOREC 0$$' $(BUILD)/bool.ir
	@grep -q '^OK$$' $(BUILD)/bool.ir
	@$(TARGET) 'int main(){ int x=5; int *p=&x; putint((_Bool)-5); putint((_Bool)*p); putint((_Bool)&x); }' > $(BUILD)/bool-cast-ambiguous.ir
	@grep -q '^NEG$$' $(BUILD)/bool-cast-ambiguous.ir
	@grep -q '^PCMPNE$$' $(BUILD)/bool-cast-ambiguous.ir
	@grep -q '^OK$$' $(BUILD)/bool-cast-ambiguous.ir
	@$(TARGET) 'typedef int Idx; int main(){ int sum=0; for(int i=0,j=10;i<3;i++,j--) sum+=i+j; for(int i=0;i<2;i++) sum+=i; for(int i=0;i<2;i++) for(int j=0;j<2;j++) sum+=i*10+j; for(const char *p="abc";*p;p++) sum+=*p; for(Idx k=0;k<2;k++) sum+=k; return sum; }' > $(BUILD)/for-decl.ir
	@grep -q '^OK$$' $(BUILD)/for-decl.ir
	@$(TARGET) 'int main(){ int i=99; int sum=0; for(int i=0;i<3;i++) sum+=i; putint(sum); putint(i); }' > $(BUILD)/for-decl-scope.ir
	@grep -q '^OK$$' $(BUILD)/for-decl-scope.ir
	@if $(TARGET) 'int main(){ for(int k=0;k<2;k++) {} return k; }' > $(BUILD)/for-decl-outside.ir 2> $(BUILD)/for-decl-outside.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/for-decl-outside.ir
	@$(TARGET) 'struct Packet{int len; char data[];}; struct A{char tag; int vals[];}; struct C{int n; char tag; char data[];}; int main(){ putint(sizeof(struct Packet)); putint(sizeof(struct A)); putint(sizeof(struct C)); }' > $(BUILD)/flex-array-size.ir
	@grep -q '^PUSH 4$$' $(BUILD)/flex-array-size.ir
	@grep -q '^PUSH 8$$' $(BUILD)/flex-array-size.ir
	@grep -q '^OK$$' $(BUILD)/flex-array-size.ir
	@$(TARGET) 'struct Packet{int len; char data[];}; struct VI{int n; int items[];}; typedef struct{int n; char buf[];} Msg; int main(){ char mem[32]; struct Packet *p; struct VI *v; Msg *m; char *q; p=(struct Packet*)mem; v=(struct VI*)mem; m=(Msg*)mem; p->data[2]=65; q=p->data; q[2]=66; m->buf[1]=67; v->items[1]=99; putint(*(&p->data[2])); }' > $(BUILD)/flex-array-access.ir
	@grep -q '^IPADD c$$' $(BUILD)/flex-array-access.ir
	@grep -q '^IPADD i$$' $(BUILD)/flex-array-access.ir
	@grep -q '^OK$$' $(BUILD)/flex-array-access.ir
	@if $(TARGET) 'struct Bad{char a[]; int x;}; int main(){ return 0; }' > $(BUILD)/flex-array-not-last.ir; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/flex-array-not-last.ir
	@if $(TARGET) 'struct Bad{char a[];}; int main(){ return 0; }' > $(BUILD)/flex-array-alone.ir; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/flex-array-alone.ir
	@if $(TARGET) 'union Bad{int x; char a[];}; int main(){ return 0; }' > $(BUILD)/flex-array-union.ir; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/flex-array-union.ir
	@if $(TARGET) 'struct P{int n; char data[];}; int main(){ struct P *p; putint(sizeof(p->data)); }' > $(BUILD)/flex-array-size-member.ir; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/flex-array-size-member.ir
	@$(TARGET) 'int __func__; int main(){ return 0; }' > $(BUILD)/func-name-global.ir
	@! grep -q '^GARRAY __str' $(BUILD)/func-name-global.ir
	@grep -q '^OK$$' $(BUILD)/func-name-global.ir
	@$(TARGET) 'int f(void){ static int a[2] = {1, -2}; static const char* s[] = { "x", "y" }; return a[1]; } int main(){ return f(); }' > $(BUILD)/static-local-list.ir
	@grep -q '^GINIT a 1 -2$$' $(BUILD)/static-local-list.ir
	@grep -q '^GARRAY s p 2 1$$' $(BUILD)/static-local-list.ir
	@grep -q '^GINITADDR s 1 __str1$$' $(BUILD)/static-local-list.ir
	@! grep -q '__static_init_' $(BUILD)/static-local-list.ir
	@grep -q '^OK$$' $(BUILD)/static-local-list.ir
	@if $(TARGET) 'int main(){ return (1; }' > $(BUILD)/invalid.ir 2> $(BUILD)/invalid.err; then exit 1; fi
	@grep -q '^FAIL$$' $(BUILD)/invalid.ir
	@$(TARGET) 'float g; int main(){ float x; x=1.5; x++; ++x; g--; return 0; }' > $(BUILD)/float-incdec.ir
	@grep -q '^LOADF 0$$' $(BUILD)/float-incdec.ir
	@grep -q '^STOREF 0$$' $(BUILD)/float-incdec.ir
	@grep -q '^STOREGF g$$' $(BUILD)/float-incdec.ir
	@! grep -q '^LOADD 0$$\|^STORED 0$$\|^LOADGD g$$\|^STOREGD g$$' $(BUILD)/float-incdec.ir
	@$(TARGET) "$$(printf '#defmodel LP64\ndouble f(double x){ return x; } int v(int n, ...); int main(){ float a; a=1.5; f(a); v(1, a); return 0; }')" > $(BUILD)/float-arg-class.ir
	@grep -q '^CALLP f 1 d:d$$' $(BUILD)/float-arg-class.ir
	@grep -q '^CALL v 2 i:id$$' $(BUILD)/float-arg-class.ir
	@$(TARGET) 'float tiny = 1.401298464e-45; float sub = -1e-40; int main(){ return 0; }' > $(BUILD)/float-subnormal.ir
	@grep -q '^GINITF tiny 0 1$$' $(BUILD)/float-subnormal.ir
	@grep -q '^GINITF sub 0 2147555010$$' $(BUILD)/float-subnormal.ir
	@$(TARGET) "$$(printf '#defmodel LP64\nlong g = 4294967296L; long h = -4294967297L; int main(){ return 0; }')" > $(BUILD)/long-init64.ir
	@grep -q '^GINITQ g 0 1 0$$' $(BUILD)/long-init64.ir
	@grep -q '^GINITQ h 0 4294967294 4294967295$$' $(BUILD)/long-init64.ir
	@$(TARGET) 'int g[5] = { [1] = 10, 20, [4] = 40, }; int c[] = { [3] = 7 }; int d[3] = { [1] = 5, [1] = 8 }; int e[6] = { [1 + 2] = 55 }; int m[3] = { [1] = 5 }, b = 7; static const char *names[3] = { [2] = "hi", }; int main(){ static int s[] = { [2] = 7, [0] = 3, }; int a[5] = { [1] = 10, 20, [4] = 40, }; const char *p = names[2]; return g[1] + c[3] + d[1] + e[3] + m[1] + b + p[0] + s[0] + s[2] + a[3] + a[4]; }' > $(BUILD)/desig-init.ir
	@grep -q '^GINIT g 1 10$$' $(BUILD)/desig-init.ir
	@grep -q '^GINIT g 2 20$$' $(BUILD)/desig-init.ir
	@grep -q '^GINIT g 4 40$$' $(BUILD)/desig-init.ir
	@grep -q '^GARRAY c i 4 0$$' $(BUILD)/desig-init.ir
	@grep -q '^GINIT d 1 8$$' $(BUILD)/desig-init.ir
	@grep -q '^GINIT e 3 55$$' $(BUILD)/desig-init.ir
	@grep -q '^GINITADDR names 2 __str0$$' $(BUILD)/desig-init.ir
	@grep -q '^OK$$' $(BUILD)/desig-init.ir
	@if $(TARGET) 'int bad[3] = { [3] = 1 }; int main(){ return 0; }' > $(BUILD)/desig-oob.ir 2> $(BUILD)/desig-oob.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/desig-oob.ir
	@if $(TARGET) 'int bad2[3] = { [-1] = 1 }; int main(){ return 0; }' > $(BUILD)/desig-neg.ir 2> $(BUILD)/desig-neg.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/desig-neg.ir
	@if $(TARGET) 'int bad3[3] = { 1, , 2 }; int main(){ return 0; }' > $(BUILD)/desig-dblcomma.ir 2> $(BUILD)/desig-dblcomma.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/desig-dblcomma.ir
	@$(TARGET) 'struct P { int x; int y; }; struct S { int a; int b; int c; }; struct Item { const char *name; int val; }; struct Item gi = { .val = 42, }; int main(){ struct P p = { .y = 20, .x = 10, }; struct S s = { .b = 7 }; struct S t = { .b = 2, 3 }; struct P q = { .x = 1, .x = 9 }; struct Item li = { .val = 42, .name = "ok", }; const char *nm = li.name; return p.x + p.y + s.a + s.b + s.c + t.b + t.c + q.x + q.y + gi.val + (int)(gi.name == 0) + li.val + nm[0]; }' > $(BUILD)/struct-desig-init.ir
	@grep -q '^GINITAT gi 0+1P i 42$$' $(BUILD)/struct-desig-init.ir
	@grep -q '^PUSHADDR G __str0$$' $(BUILD)/struct-desig-init.ir
	@grep -q '^OK$$' $(BUILD)/struct-desig-init.ir
	@$(TARGET) 'struct Item { const char *name; int val; }; struct Item gi = { .name = "ok", .val = 42 }; int main(){ return gi.val; }' > $(BUILD)/struct-desig-gstr.ir
	@grep -q '^GINITADDRAT gi 0 __str0$$' $(BUILD)/struct-desig-gstr.ir
	@grep -q '^OK$$' $(BUILD)/struct-desig-gstr.ir
	@if $(TARGET) 'struct P { int x; int y; }; int main(){ struct P p = { .nope = 1 }; return p.x; }' > $(BUILD)/struct-desig-unk.ir 2> $(BUILD)/struct-desig-unk.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/struct-desig-unk.ir
	@if $(TARGET) 'int main(){ int a[2] = { .x = 1 }; return a[0]; }' > $(BUILD)/struct-desig-arr.ir 2> $(BUILD)/struct-desig-arr.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/struct-desig-arr.ir
	@if $(TARGET) 'struct P { int x; int y; }; int main(){ struct P p = { [0] = 1 }; return p.x; }' > $(BUILD)/struct-desig-idx.ir 2> $(BUILD)/struct-desig-idx.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/struct-desig-idx.ir
	@$(TARGET) 'typedef struct { int x; int y; } Point; int sum_p(Point p){ return p.x + p.y; } int read_p(Point *p){ return p->x * 10 + p->y; } Point mk_p(void){ return (Point){ .x = 7, .y = 8 }; } int sum_a(int *a, int n){ int i; int s = 0; for (i = 0; i < n; i++) s += a[i]; return s; } int main(){ Point p = (Point){ .y = 20, .x = 10, }; int *ap = (int[]){ 10, 20, 30 }; const char **sp = (const char *[]){ "a", "b" }; const char *s1 = sp[1]; int v = (int){ 42 }; const char *hi = (const char *){ "hi" }; p = (Point){ .x = 5, .y = 6 }; return p.x + p.y + sum_p((Point){ .x = 3, .y = 4 }) + read_p(&(Point){ .x = 1, .y = 2 }) + mk_p().x + (Point){ .x = 3, .y = 4 }.y + ap[2] + (int[5]){ [2] = 7 }[2] + sum_a((int[]){ 1, 2, 3 }, 3) + s1[0] + v + hi[0]; }' > $(BUILD)/compound-lit.ir
	@grep -q '^LARRAY ' $(BUILD)/compound-lit.ir
	@grep -q '^OK$$' $(BUILD)/compound-lit.ir
	@$(TARGET) 'struct B { unsigned int a : 3; unsigned int b : 3; }; union U { int x; int y; }; int main(){ long l = (long)(int){ 42 }; double d = (double){ 42 }; double e = (double){ 1.5 }; struct B *b = &(struct B){ .a = 1, .b = 2 }; union U *u = &(union U){ .x = 7 }; return (int)l + (int)d + (int)e + b->b + u->x; }' > $(BUILD)/clit-review.ir
	@grep -q '^OK$$' $(BUILD)/clit-review.ir
	@$(TARGET) 'int g; struct S { int *p; int x; }; struct S a[2]; struct S *q = &a[1]; struct P { int x; int y; }; struct P r[1] = { [0] = { 1, 5 }, [0] = { 9 } }; double d = 1 + 2; int main(){ struct S s = { &g, 1 }; int *t[1] = { &g }; return s.x + *t[0]; }' > $(BUILD)/init-review.ir
	@grep -q '^OK$$' $(BUILD)/init-review.ir
	@grep -q '^GINITADDR q 0 a 4+1P$$' $(BUILD)/init-review.ir
	@grep -q '^GINITAT r 0 i 9$$' $(BUILD)/init-review.ir
	@if grep -q '^GINITAT r 4 ' $(BUILD)/init-review.ir; then exit 1; fi
	@grep -q '^GINITD d 0 1074266112 0$$' $(BUILD)/init-review.ir
	@test `grep -c '^ADDRG g$$' $(BUILD)/init-review.ir` -ge 2
	@if $(TARGET) 'long long b = 4294967296LL + 1; int main(){ return 0; }' > $(BUILD)/init-q64.ir 2> $(BUILD)/init-q64.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/init-q64.ir
	@$(TARGET) 'int tw(int a){ return a; } int (*gfp)(int); static int (*sfp)(int) = tw; struct S { int a; int (*fp)(int); }; struct T { int x; int y; }; int main(){ int i; int j; struct S s; struct T t; char *r; i = 1, j = 2; i++, j--; gfp = tw; s.fp = tw; r = (char *)&t; ((struct T *)r)->y = 3; return gfp(i) + sfp(j) + s.fp(1) + ((struct T *)r)->y + (int)offsetof(struct T, y) + (int)sizeof(const char); }' > $(BUILD)/kb-silent.ir
	@grep -q '^OK$$' $(BUILD)/kb-silent.ir
	@grep -q '^GINITADDR sfp 0 tw$$' $(BUILD)/kb-silent.ir
	@$(TARGET) 'char g[400] = "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"; const char *u[2] = { "ab", "cd" }; struct S { int x; int y; }; int main(){ int i; float f; double d; unsigned int n; struct S *s; i = 2; f = .5f; d = n; s = &(struct S){ .y = i + 1 }; return u[1][0] + g[299] + s->y + (int)f; }' > $(BUILD)/limits.ir
	@grep -q '^OK$$' $(BUILD)/limits.ir
	@grep -q '^FROUND$$' $(BUILD)/limits.ir
	@grep -q '^GINIT g 299 120$$' $(BUILD)/limits.ir
	@grep -q '^Q2D$$' $(BUILD)/limits.ir
	@grep -q '^LARRAY ' $(BUILD)/limits.ir
	@$(TARGET) 'int a[2]; int *t[1] = { a }; int main(){ t[0][1] = 5; t[0][1] += 2; return a[1]; }' > $(BUILD)/ptrset.ir
	@grep -q '^OK$$' $(BUILD)/ptrset.ir
	@if $(TARGET) 'const char *u[1]; int main(){ u[0][0] = 65; return 0; }' > $(BUILD)/ptrset-const.ir 2> $(BUILD)/ptrset-const.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/ptrset-const.ir
	@grep -q '^I2D$$' $(BUILD)/clit-review.ir
	@grep -q '^PUSHD 1073217536 0$$' $(BUILD)/clit-review.ir
	@grep -q '^BFSTORE 3 3 0$$' $(BUILD)/clit-review.ir
	@if $(TARGET) 'struct P { int x; int y; }; int main(){ struct P p = (struct P){ .nope = 1 }; return p.x; }' > $(BUILD)/clit-unk.ir 2> $(BUILD)/clit-unk.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/clit-unk.ir
	@if $(TARGET) 'int main(){ int *p = (int[]){ .x = 1 }; return p[0]; }' > $(BUILD)/clit-farr.ir 2> $(BUILD)/clit-farr.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/clit-farr.ir
	@if $(TARGET) 'struct P { int x; int y; }; int main(){ struct P p = (struct P){ [0] = 1 }; return p.x; }' > $(BUILD)/clit-astr.ir 2> $(BUILD)/clit-astr.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/clit-astr.ir
	@if $(TARGET) 'int main(){ int *p = (int[2]){ 1, 2, 3 }; return p[0]; }' > $(BUILD)/clit-arr-many.ir 2> $(BUILD)/clit-arr-many.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/clit-arr-many.ir
	@if $(TARGET) 'struct P { int x; int y; }; int main(){ struct P p = (struct P){ 1, 2, 3 }; return p.x; }' > $(BUILD)/clit-str-many.ir 2> $(BUILD)/clit-str-many.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/clit-str-many.ir
	@if $(TARGET) 'int main(){ int x = (int){ 1, 2 }; return x; }' > $(BUILD)/clit-scl-many.ir 2> $(BUILD)/clit-scl-many.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/clit-scl-many.ir
	@$(TARGET) 'unsigned long long x; unsigned int u; long long s; int main(){ x = 18446744073709551615ULL; s = u; if (x > 5) x = x / 3; x >>= 2; x = x % 7; return (int)x; }' > $(BUILD)/ullong.ir
	@grep -q '^QCMPUGT$$' $(BUILD)/ullong.ir
	@grep -q '^QUDIV$$' $(BUILD)/ullong.ir
	@grep -q '^QUSHR$$' $(BUILD)/ullong.ir
	@grep -q '^QUMOD$$' $(BUILD)/ullong.ir
	@grep -q '^U2Q$$' $(BUILD)/ullong.ir
	@grep -q '^PUSHQ 4294967295 4294967295$$' $(BUILD)/ullong.ir
	@$(TARGET) 'long int a; short int b; long long int c; unsigned long long int d; signed long long e; unsigned short int f; unsigned long int g; int main(){ return sizeof(long long int) + sizeof(unsigned long long) + sizeof(short int); }' > $(BUILD)/int-words.ir
	@grep -q '^GLOBAL a 0 i 0$$' $(BUILD)/int-words.ir
	@grep -q '^GLOBAL b 0 h 0$$' $(BUILD)/int-words.ir
	@grep -q '^GARRAY d q 1 0$$' $(BUILD)/int-words.ir
	@grep -q '^PUSH 8$$' $(BUILD)/int-words.ir
	@grep -q '^OK$$' $(BUILD)/int-words.ir
	@$(TARGET) 'extern int printf(const char *, ...); long long v; int main(){ printf("%lld", v); return 0; }' > $(BUILD)/callext-ll.ir
	@grep -q '^CALLEXT printf 2 1 48$$' $(BUILD)/callext-ll.ir
	@$(TARGET) 'enum E { A = 1 << 3, B, C = A + 0x10, }; enum { P0, P1, }; int x = C * 2; int f[3] = { 1 | 2, sizeof(int), P1 }; int main(){ return B; }' > $(BUILD)/enum-const.ir
	@grep -q '^GLOBAL x 48 i 0$$' $(BUILD)/enum-const.ir
	@grep -q '^GINIT f 0 3$$' $(BUILD)/enum-const.ir
	@grep -q '^GINIT f 1 4$$' $(BUILD)/enum-const.ir
	@grep -q '^GINIT f 2 1$$' $(BUILD)/enum-const.ir
	@grep -q '^PUSH 9$$' $(BUILD)/enum-const.ir
	@$(TARGET) 'int v; int arr[3]; int *t[2] = { &v, &arr[2] }; int *pe = &arr[1]; int tw(int a){ return a; } typedef int (*FN)(int); FN fs = tw; int main(){ return 0; }' > $(BUILD)/addr-const.ir
	@grep -q '^GINITADDR t 0 v$$' $(BUILD)/addr-const.ir
	@grep -q '^GINITADDR t 1 arr 8$$' $(BUILD)/addr-const.ir
	@grep -q '^GINITADDR pe 0 arr 4$$' $(BUILD)/addr-const.ir
	@grep -q '^GINITADDR fs 0 tw$$' $(BUILD)/addr-const.ir
	@$(TARGET) 'typedef struct { const char *n; int f; } P; int g; struct R { int *p; int k; }; P t[] = { { "a", 1 }, [2] = { .f = 3 } }; struct R r[1] = { { &g, 5 } }; struct Q { int a; int b; }; struct Q fl[2] = { 1, 2, 3, 4 }; int main(){ return t[0].f; }' > $(BUILD)/struct-array.ir
	@grep -q '^GARRAY t c 12+3P 0$$' $(BUILD)/struct-array.ir
	@grep -q '^GINITADDRAT t 0 __str0$$' $(BUILD)/struct-array.ir
	@grep -q '^GINITAT t 8+3P i 3$$' $(BUILD)/struct-array.ir
	@grep -q '^GINITADDRAT r 0 g$$' $(BUILD)/struct-array.ir
	@grep -q '^GINITAT fl 12 i 4$$' $(BUILD)/struct-array.ir
	@grep -q '^OK$$' $(BUILD)/struct-array.ir
	@if $(TARGET) 'int main(){ int *p = (int[]){ }; return p[0]; }' > $(BUILD)/clit-empty.ir 2> $(BUILD)/clit-empty.err; then exit 1; fi
	@grep -q '^SEMERR$$' $(BUILD)/clit-empty.ir
	@$(TARGET) 'int f(int *p){ --*p; return ++*p; }' > $(BUILD)/preinc-deref.ir
	@$(TARGET) 'int f(int *p){ --(*p); return ++(*p); }' > $(BUILD)/preinc-deref-paren.ir
	@grep -q '^OK$$' $(BUILD)/preinc-deref.ir
	@cmp -s $(BUILD)/preinc-deref.ir $(BUILD)/preinc-deref-paren.ir
	@awk 'BEGIN { for (i = 0; i < 24000; i++) printf "int f%d(void) { return %d; }\n", i, i; print "int main(void) { return f23999(); }" }' > $(BUILD)/big.i
	@test `wc -c < $(BUILD)/big.i` -gt 600000
	@$(TARGET) @$(BUILD)/big.i > $(BUILD)/big.ir
	@grep -q '^FUNC main' $(BUILD)/big.ir
	@$(TARGET) 'char g[] = "ä€"; int v; int main(){ const char a[ ] = "ö" "b"; int n[] = { 1, [4] = 2, }; int *t[] = { &v, &v }; char c[] = { 65, 0 }; return sizeof(a) + sizeof n + g[0]; }' > $(BUILD)/utf8-open.ir
	@grep -q '^OK$$' $(BUILD)/utf8-open.ir
	@grep -q '^GARRAY g c 6 0$$' $(BUILD)/utf8-open.ir
	@grep -q '^GINIT g 0 195$$' $(BUILD)/utf8-open.ir
	@grep -q '^LARRAY 0 c 4$$' $(BUILD)/utf8-open.ir
	@grep -q '^LARRAY 1 i 5$$' $(BUILD)/utf8-open.ir
	@grep -q '^LARRAY 2 p 2$$' $(BUILD)/utf8-open.ir
	@grep -q '^LARRAY 3 c 2$$' $(BUILD)/utf8-open.ir
	@if $(TARGET) 'int main(){ int n[]; return 0; }' > $(BUILD)/open-noinit.ir 2> $(BUILD)/open-noinit.err; then exit 1; fi
	@grep -q 'array size must be positive' $(BUILD)/open-noinit.err
	@$(TARGET) --help | grep -q '^Usage:'
	@echo 'qcir smoke test: OK'

clean:
	rm -rf $(BUILD)
