Quant9 — Generics (draft, monomorphisation only)
================================================

Summary
-------
At first we support parametric containers (Array<K>, Map<K,V>) by
monomorphisation: for every type instance actually used, the compiler creates
a concrete type instance (Array_int32, Map_string_int32). This keeps code
generation simple and fast (no boxing/erasure).

Syntax (small and precise)
--------------------------
- Generic type usage: Identifier "<" TypeList ">"  (e.g. Array<int32>, Map<string,int32>)
- The array syntax T[n] stays optional for fixed-size arrays (legacy)

EBNF (addition, short)
----------------------
SimpleType = Identifier [ "<" TypeList ">" ] .
TypeList   = Type { "," Type } .
Type       = SimpleType | PointerType | ArrayType .
PointerType= "*" Type .
ArrayType  = Type "[" Number "]" .

Example source (Quant9)
-----------------------
# declare and use a typed array
function example_array() : int {
    let a : Array<int32> = new Array<int32>(10);  # allocate 10 elements
    let i : int32 = 3;
    a[i] = 42;
    let x : int32 = a[i];
    return x;
}

Monomorphisation — procedure (short)
------------------------------------
1. Parser/AST: recognizes SimpleType "Array<int32>" and creates a TypeUse node.
2. Type checker: at the first occurrence of Array<T> with a concrete T it
   creates a ConcreteType entry: Array_int32 with element_size = sizeof(int32).
3. Lowering: all operations on Array<int32> (alloc, index, load, store)
   are mapped in the IR to the concrete ConcreteType (no boxing).
4. Backend: works against ConcreteType layouts; no generic runtime needed.

Lowering example (to the QCC stack IR)
--------------------------------------
Source line: a[i] = 42;
Assumptions: local pointer slot for `a` at index P_SLOT, local int slots for i (LIDX)

QIR (schematisch):
  ; compute address p' = ptr + i * sizeof(elem)
  LOADP P_SLOT         ; -> p
  LOADL LIDX           ; -> idx
  PUSH <element_size>  ; -> size
  MUL                  ; idx * size
  PADD i  (uses typetag for element)   ; p, idx -> p'
  PUSH 42
  STOREIND <typetag>   ; write value through pointer

(Lowering note: PADD / IPADD vs PTRINDEX may be used depending on exact IR opcodes.
 On our QIR: PTRINDEX <typetag> / LOADIND/STOREIND are available and preferred.)

Array allocation (new Array<int32>(n))
--------------------------------------
Lower to runtime allocator call + store pointer:
  PUSH n
  PUSH <element_size>
  CALL AllocArray 2    ; runtime returns pointer p to block (zeroed or uninit per policy)
  STOREP P_SLOT

Map<K,V> sketch
---------------
- Map literal/creation lowered to runtime map_create(elem_key_size, elem_value_size)
- Iteration (for k,v in map) lowered to map_iterator_init; loop over buckets via calls to
  runtime iterator functions (map_iter_next -> returns (hasNext, keyPtr, valPtr)).
- Concrete Map instantiation: Map_string_int32 has concrete key/value layout and helper
  functions (map_get_string_int32, map_put_string_int32).

Design decisions (short)
------------------------
- Monomorphisation: einfache Codegen, no boxing; recommended default.
- Cross‑module: instantiate per compilation unit; linker may dedupe identical instantiations
  by name-mangling scheme (later phase).
- No generic methods in Phase 1; only container types.

Next steps (technical)
----------------------
- Implement AST node support for SimpleType with type arguments.
- Extend typechecker to register ConcreteType entries on first use.
- Lower Array/Map ops to concrete-type IR sequences (example above).
- Add tests: Array<int32> indexing, Array<*Controller> with pointer elem, Map<string,int32> put/get.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
