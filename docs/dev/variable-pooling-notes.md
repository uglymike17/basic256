# Variable pooling and recurse-array reuse: notes

Working notes for the plan in "BASIC256 Variable pooling and recurse-array
reuse" (2026-12-17), on `v2.4.Alpha`. Phase 0 maps the code as it is and
records the numbers to beat; nothing in the interpreter changed for it.

Line numbers are as of commit f4139a8.

## 1. How variables are stored today

### Classes

There are two classes, both in `src/core/Variables.h` / `Variables.cpp`:

* `Variable` (Variables.h:13) holds exactly one member, `DataElement *data`.
  Its constructor (Variables.cpp:17) does `data = new DataElement()`, its
  destructor (Variables.cpp:21) `delete(data)`. A `Variable` is therefore 8
  bytes plus heap overhead, and making one costs two allocations: the
  `Variable` itself from the system allocator, and its `DataElement` from the
  existing `DataElement` free list (DataElement.cpp:34).
* `Variables` (Variables.h:24) is the whole variable store for a run: one per
  `Interpreter`, made in `Interpreter::initialize()` (Interpreter.cpp:1450,
  `new Variables(numsyms)`) and deleted in `Interpreter::cleanup()`
  (Interpreter.cpp:1615).

There is **no separate array or map storage class to pool.** An array, map or
record lives inside the variable's `DataElement` (`arr`/`map`/`rec`, a union in
DataElement.h), as a `DataElementArray` holding a `std::vector<DataElement>`
by value. A local `DIM` therefore allocates that vector (one allocation for the
array header, one for the element block) on top of the `Variable`; pooling
`Variable` does not touch it.

### Where Variable objects are created and destroyed

* Created: only in `Variables::getAt()` (Variables.cpp:131,
  `v = new Variable()`), the first time a slot is read or written. There is no
  other `new Variable` anywhere in `src/`.
* Destroyed: only in `Variables::decreaserecurse()` (Variables.cpp:98, the
  `delete varmap[recurselevel][i]` loop), which also runs for every level left
  when `~Variables()` unwinds (Variables.cpp:46).

### What one call level costs

`varmap` is a `std::vector<Variable**>`, one entry per call level. Each entry
is a raw array `Variable*[numsyms]`, indexed by symbol number.

`Variables::increaserecurse()` (Variables.cpp:69), run by
`OP_INCREASERECURSE` at the start of every FUNCTION and SUBROUTINE body:

1. `varmap.resize(recurselevel+1)` (no allocation once the vector has grown to
   that depth: shrinking a vector keeps its capacity);
2. `varmap[recurselevel] = new Variable*[numsyms]`, a system allocation of
   `8 * numsyms` bytes;
3. a loop setting all `numsyms` slots to `NULL`.

`Variables::decreaserecurse()` (Variables.cpp:93), run by `OP_DECREASERECURSE`
before every `RETURN` / `END FUNCTION` / `END SUBROUTINE`, and by
`Interpreter::decreaserecurse()` (Interpreter.cpp:1105) which the TRY/CATCH
unwind also uses (Interpreter.cpp:1856):

1. a loop over all `numsyms` slots, deleting each `Variable` that was made
   (each delete also frees its `DataElement` back to the free list, and with it
   any array, map, record or string it held);
2. `delete[]` of the slot array;
3. `varmap.resize(recurselevel)`.

The important point for Phase 2: **`numsyms` is the size of the whole symbol
table**, not the number of locals. It counts every variable, function,
subroutine and label in the program, plus the internal labels the compiler
makes for each IF, loop and function (`getInternalSymbol`). So every call
costs an allocation of, two passes over, and a free of a table whose size
grows with the size of the program, even for a function with one parameter.
The measurements in section 4 show what that costs.

`Interpreter` keeps one more per-level structure, `forstacklevel`
(`std::vector<forframe*>`, Interpreter.h:316), which saves the caller's FOR
stack pointer. It only grows and never frees, so it is already reused.

### Eager or lazy

Lazy. A new level is all `NULL`; `getAt()` makes a `Variable` the first time a
slot is touched. The compiler emits an `OP_VAR_SET` for every parameter
(basicParse.y, after `OP_INCREASERECURSE`) and, for a FUNCTION, one more for
the return variable (initialised to 0), so a call with *p* parameters makes
*p* `Variable`s on entry (*p*+1 for a FUNCTION), and one more for each local
the body touches.

### Global, local and GLOBAL-declared variables

* Level 0 is the main program. Its slot array is made by the
  `increaserecurse()` in the `Variables` constructor and freed only by
  `~Variables()`.
* `isglobal` (`bool[numsyms]`, set by `makeglobal()` for `GLOBAL`) redirects
  `getAt()` to level 0 whatever level is asked for (Variables.cpp:128). A
  GLOBAL variable therefore never has a `Variable` at a level above 0, and
  `decreaserecurse()` never sees one.
* `unassign()` (Variables.cpp:205) also picks level 0 for a global.
* A by-reference parameter (`ref(x)`, or a parameter declared `ref()`) is a
  `DataElement` of type `T_REF` holding the target's symbol number
  (`intval`) and level (`level`), pushed by `OP_VAR_REF`
  (Interpreter.cpp:2433, `stack->pushRef(i, recurselevel)`). `setData()`
  stores a `T_REF` at the current level without following it
  (Variables.cpp:166); `get()` follows the chain down
  (Variables.cpp:108). A REF is a *(symbol, level)* pair, not a pointer, and it
  always points to the caller's level or lower, which outlives the callee. So
  clearing and reusing a level in Phase 2 cannot leave a REF dangling that is
  not dangling today.

### Threads

The interpreter is a `QThread` (Interpreter.h:184); `initialize()`,
`run()` and `cleanup()` all run on it, so `Variables` is made, used and
destroyed there.

**The GUI thread does touch `Variable` objects**, through the variable watch
window (`src/gui/VariableWin.cpp`):

* `Interpreter::watchvariable()` and `watchallvariables()` emit
  `varWinAssign(Variables**, varnum, level, ...)`, connected with
  `Qt::BlockingQueuedConnection` (RunController.cpp:297-302). The interpreter
  thread is blocked until the slot returns, so the two threads never run at
  once.
* The slots (VariableWin.cpp:194, 228, 261) call
  `(*variables)->getAt(varnum, level)`, and **`getAt()` creates a `Variable`
  when the slot is empty**. In the normal flow the variable already exists
  (the interpreter just assigned it, or `watchallvariables()` only sends
  assigned ones through `isAssignedAt()`, which never creates). The case
  where the GUI thread does create one: `watchvariable()` on a by-reference
  parameter whose caller variable was never assigned, for example
  `call foo(ref(x))` with `x` never set, emits the REF's target, which has no
  `Variable` yet.
* The GUI thread never deletes a `Variable`; every delete is on the
  interpreter thread.

Consequence for Phase 1: a `thread_local` pool like the `DataElement` one stays
correct (a block taken by the GUI thread from the system allocator and later
returned to the interpreter thread's free list is just memory changing hands;
`DataElement` already does exactly this today when the GUI thread makes a
`Variable`), but the debug-build "interpreter thread only" assert the plan asks
for would fire in that case. The clean fix is a non-creating lookup for the
watch window (it should never create variables anyway); that is a change to
the watch window and is left for the user to decide.

### Problems found on the way (not fixed, outside this work)

* `Interpreter::watchvariable()` (Interpreter.cpp:545, 561, 577), following a
  REF chain, calls `variables->getAt(i, level)` with the *original* symbol `i`
  instead of the REF's target `varnum`. It can create a stray `Variable` for
  `i` at the caller's level, and stops following a chain of two or more REFs
  at the wrong place.
* `Variables::debug()` (Variables.cpp:59), used by the undocumented
  `debuginfo`, dereferences every slot of every level without checking for
  `NULL`, so it crashes on any slot that was never touched, which is nearly
  all of them.

## 2. Benchmark cases

The plan names `bench.kbs`, `run_bench.sh` and `run_bench.ps1`. None existed:
the repository has `TestSuite/Benchmark/benchmark.kbs`, which ships in every
release, prints a table and has no checksums. So, rather than change the
shipped benchmark's output:

* the five new cases are in a new file, `TestSuite/Benchmark/callbench.kbs`.
  Each prints `. name - Nms` (the same form as `benchmark.kbs`) and
  `checksum name = value`;
* `.github/scripts/run_bench.ps1` and `run_bench.sh` run `benchmark.kbs` and
  `callbench.kbs` under `-s` N times, print the median per case, check that
  every run printed the same checksums, and write a CSV that a later run can
  name with `-Baseline` (ps1) or as the third argument (sh) to get a speedup
  and a checksum-match column. They exit 1 on any checksum mismatch.

The existing `benchmark.kbs` cases have no checksums; for them correctness is
checked by the TestSuite instead.

Sizes: the plan's `fib(25)` takes under 100 ms here, too short to time
reliably, so `fib_rec` is `fib(30)` and `ackermann` is `ack(3, 8)` (both about
a second), `ref_params` makes 700,000 loop passes (two calls each).

| case | what it does |
| --- | --- |
| fib_rec | `fib(30)`: 2,692,537 calls, one parameter |
| ackermann | `ack(3, 8)`: about 2.8 million calls, two parameters, depth up to 2,047 |
| sub_calls | 1,000,000 calls to a SUBROUTINE with 2 parameters and 3 locals |
| array_locals | 100,000 calls to a FUNCTION that DIMs a 100-element local array and fills it |
| ref_params | 700,000 passes, each calling a SUBROUTINE with a variable and an array by reference and a FUNCTION with a variable by reference |

## 3. Baseline

Machine: AMD Ryzen 9 5900X, Windows 11, MSVC 2022 Release (`/O2`), Qt 6.11.1
(the local toolchain; CI builds against 6.12.1), commit f4139a8. Five runs of
both programs under `-s` with `run_bench.ps1 -Runs 5`. Every run printed the
same checksums. The medians and every individual run of all 62 cases are in
`docs/dev/variable-pooling-baseline.csv`, which later phases pass as
`-Baseline`.

| case | median (ms) | runs (ms) | checksum |
| --- | ---: | --- | --- |
| fib_rec | 1056 | 1082 1056 992 1000 1250 | 832040 |
| ackermann | 1343 | 1387 1316 1343 1334 1730 | 2045 |
| sub_calls | 832 | 869 809 832 799 1133 | 997265741 |
| array_locals | 1518 | 1518 1508 1605 1513 2107 | 59999580 |
| ref_params | 965 | 965 977 964 955 1596 | 123047480 |
| function calls (benchmark.kbs) | 380 | 380 355 356 486 510 | - |
| subroutine calls (benchmark.kbs) | 371 | 398 352 353 371 416 | - |
| recursion (fibonacci 21) (benchmark.kbs) | 27 | 26 27 27 27 26 | - |

The fifth run was slower across the board (something else was busy on the
machine); the median absorbs it, but it shows why a single run is not enough.

## 4. Where a call's time goes

There is no sampling profiler usable here: `xperf`/`wpr` are installed but need
an elevated prompt for the kernel sampling logger, and the Release build has no
PDB. Instead a temporary build (never committed; the file was restored and the
Release build rebuilt afterwards) timed the three places in `Variables.cpp`
with `__rdtsc()` and wrote the share of the run's total time:

* **inc**: all of `increaserecurse()`, and within it **inc_alloc**, the
  `new Variable*[numsyms]`;
* **dec**: all of `decreaserecurse()`, split into **dec_loop** (the pass over
  the slots, including deleting each `Variable` and its `DataElement`) and
  **dec_free** (the `delete[]` of the slot array);
* **newvar**: the `new Variable()` in `getAt()`, which includes the pooled
  `new DataElement()` and its `init()`.

The instrumented build ran within the noise of the normal one (fib 983 and
1003 ms against a 1056 ms median), so the shares are a fair picture, if only
approximate: out-of-order execution smears a few cycles across the
boundaries.

| program | numsyms | calls | inc (alloc) | dec (loop / free) | newvar | **total** |
| --- | ---: | ---: | --- | --- | ---: | ---: |
| fib(30) alone | 6 | 2.69 M | 11.3% (6.5%) | 17.1% (9.9% / 2.8%) | 14.9% | **43%** |
| sub_calls alone | 12 | 1.00 M | 5.4% (3.0%) | 13.0% (9.9% / 1.2%) | 16.5% | **35%** |
| callbench.kbs, all five cases | 49 | 7.98 M | 10.6% (3.3%) | 14.7% (11.3% / 1.4%) | 10.9% | **36%** |
| fib(30) + 1,000 unused names | 1006 | 2.69 M | 51.6% (1.2%) | 36.1% (34.9% / 0.5%) | 2.9% | **91%** |
| sub_calls + 1,000 unused names | 1012 | 1.00 M | 41.5% (1.0%) | 32.2% (31.1% / 0.4%) | 5.3% | **79%** |
| benchmark.kbs, whole run | 260 | 1.07 M | 3.5% | 2.9% | 0.6% | **7%** |

The "+ 1,000 unused names" programs are the same code followed by `end` and
1,000 assignments that never run; they only make the symbol table bigger.
Timed on the normal Release build (three runs each):

| program | normal | + 1,000 unused names | slower by |
| --- | --- | --- | ---: |
| fib(30) | 1239 900 1015 ms | 6079 5601 5686 ms | about 5.6x |
| sub_calls | 845 825 810 ms | 2813 2633 2595 ms | about 3.2x |

`benchmark.kbs` shows the same effect at a realistic size: with 260 symbols
its "function calls" line costs about 0.75 microseconds a call, twice what
the same kind of call costs in the 6-symbol `fib` program.

What this says:

1. **The gate is passed by a wide margin.** Allocation alone (inc_alloc,
   dec_free, most of newvar and the deletes inside dec_loop) is roughly a
   quarter of fib and sub_calls, against the 5% threshold the plan set. Call
   setup and teardown together are 35-45% of a call-heavy program even with
   a tiny symbol table.
2. **The biggest cost is not allocation but the size of the slot table.** With
   a realistic number of symbols, the two `numsyms`-long loops (the NULL fill
   in `increaserecurse()` and the scan in `decreaserecurse()`) dominate, and
   they grow with the *program*, not the function. In a big program they take
   most of the time of every call. Phase 2 step 3 (a "touched" list, so a
   level is cleared in proportion to what the call used) is therefore the
   most valuable item in the whole plan; keeping the table allocated without
   it would save the allocation (1-7%) but not the loops.
3. **Phase 1 is still worth having** (newvar is 11-17% with a small table),
   but its gain is capped: `Variable` is only an 8-byte wrapper around a
   `DataElement*`, so pooling it saves one system allocation and one free per
   variable per call. A larger saving would come from holding the
   `DataElement` inside `Variable` by value (one allocation less again, and
   one indirection less on every variable access), but that changes every
   `v->data` call site, which the plan rules out for Phase 1. Noted as an
   option, not done.
4. The plan's estimate of 10-30% looks low for call-heavy programs: removing
   most of the 35-45% (and much more in large programs) is plausible.
   `array_locals` will gain least, since most of its time is the
   100-assignment loop and the array's own allocation, which neither phase
   touches.

## 5. Before Phase 1: the GUI thread question

The plan says to stop if the GUI thread creates or frees `Variable` objects.
It can create one (section 1, Threads): the watch window calls the creating
`getAt()`, and in one narrow debugger case the slot is empty. It never frees
one, and it never runs at the same time as the interpreter (blocking queued
connection). A `thread_local` free list is still correct in that case, but the
requested debug assert would fire. Options:

* (recommended) give `Variables` a non-creating lookup for the watch window
  (returning `NULL` for an empty slot, the way `isAssignedAt()` already
  works) and make the watch window skip a `NULL`, so only the interpreter
  thread ever allocates; then add the assert;
* or keep the watch window as it is and leave the assert out.

Waiting for a decision before Phase 1.
