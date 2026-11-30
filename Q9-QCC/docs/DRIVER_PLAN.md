# Q9-QCC – driver project

`Q9-QCC` is the driver project inside the `Q9-QCC` repository. The program it
builds is called `qcc`.

`qcc` is not a C compiler itself. The C frontend is `qcir` in
`Q9-FRONTEND-C/q9-qcir`. The driver connects frontends, the stack IR
interpreter, backends, optimizers, assembler and linker.

The detailed planning of the tool chain and its options is kept in this file
and is updated step by step to match the implemented driver.
