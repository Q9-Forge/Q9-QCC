# qost — Q9 stack IR optimizer

`qost` is a standalone, backend-independent optimizer for Q9 stack IR files.
Build and run it from the repository root:

```sh
make -C Q9-OPTIMIZER/q9-qost
Q9-OPTIMIZER/q9-qost/build/qost input.ir output.opt.ir
```

The optimizer folds adjacent constant operations when their operands are
expressed by `PUSH` instructions. Supported operations include addition,
subtraction, multiplication, bitwise operations, comparisons, `NEG`, `NOT`,
`NOTBIT`, and `NARROWC`. Addition, subtraction, and multiplication are folded only where they can be
evaluated without signed overflow. Negation currently wraps to 32 bits,
including for the minimum signed value; this limitation must be addressed before
relying on it for that case. Positive constants above `INT32_MAX` are
left unchanged because `PUSH` does not record whether they are signed.
Unknown operations and instructions that cannot be folded are retained.

Run `make test` in this directory to check representative transformations and
compare program results before and after optimization with QCCVM. The optimizer
is invoked explicitly; it is not yet integrated into the compiler driver.
