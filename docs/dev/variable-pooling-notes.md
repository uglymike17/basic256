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

### Problems found on the way

* `Interpreter::watchvariable()` (Interpreter.cpp:545, 561, 577), following a
  REF chain, calls `variables->getAt(i, level)` with the *original* symbol `i`
  instead of the REF's target `varnum`. It can create a stray `Variable` for
  `i` at the caller's level, and stops following a chain of two or more REFs
  at the wrong place. Not fixed.
* `Variables::debug()` (Variables.cpp:59), used by the undocumented
  `debuginfo`, dereferences every slot of every level without checking for
  `NULL`, so it crashes on any slot that was never touched, which is nearly
  all of them. (Fixed in Phase 2, which had to rewrite that line anyway.)
* `UNASSIGN` of a never-used variable crashes (section 7). Not fixed.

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

Decided 2026-12-17: the first. Done in Phase 1.

## 6. Phase 1: Variable pooling

### What changed

* `Variable` has class-level `operator new(std::size_t)` and
  `operator delete(void*, std::size_t)` (Variables.h). A request for any
  other size than `sizeof(Variable)` goes to the global operators, so a future
  subclass is safe. No call site changed.
* The blocks come from chunks of 256, so the pool calls the system allocator
  once per 256 Variables. A freed block goes on an intrusive free list.
  Nothing goes back to the system during a run.
* `Variable::releasePool()` frees every chunk. `~Variables` calls it after it
  has deleted every level, so each run starts and ends with an empty pool and
  running a program again and again in the IDE does not grow the memory. It
  only frees when the live count is zero (a live `Variable` sits inside a
  chunk); a non-zero count would be a leak, and Debug builds assert on it.
* Destructors still run: deleting a pooled `Variable` deletes its
  `DataElement`, and with it any array, map, record or string.
* The free list, chunk list and live count are `thread_local`, like
  `DataElement`'s, so no locks. Debug builds assert that one thread makes and
  frees Variables from the pool's first allocation until `releasePool()`
  (the owner is a `std::atomic<std::thread::id>`). Release builds compile the
  check away (`assert`).
* The watch window no longer creates variables: `Variables::peekAt()` is
  `getAt()` without the create, returning `NULL` for an empty slot, and the
  three `VariableWin::varWinAssign()` slots use it. An empty slot is shown as
  unassigned, exactly as the empty `Variable` the old code made showed.
  `TestSuite/testsuite_variablewatch.kbs` (a manual Debug-run test) has a new
  last section for this case.
* No `#ifdef`, no compiler extension: `<atomic>`, `<thread>`, `<cassert>`,
  `alignas` and placement `new` only.

### Why not one template for both pools

The plan suggested turning `DataElement`'s pool into a template shared by both
classes. The two pools cannot share a policy without changing
`DataElement`'s behaviour, which the plan rules out:

* `DataElement`s are made on the GUI thread too and freed on the interpreter
  thread (and the other way round), so its blocks cross threads. A chunked
  pool that frees its chunks at the end of a run would free blocks another
  thread's list still holds. That is why `DataElement`'s pool gives single
  blocks back to the system past a cap of 4,096 and never frees chunks.
* `Variable`s are now made and freed on one thread only, so chunks and a
  release at the end of the run are safe for them.

So `DataElement`'s pool is untouched, and the `Variable` pool lives in
`Variables.cpp` the same way `DataElement`'s lives in `DataElement.cpp`.

### Results

`docs/dev/variable-pooling-phase1.csv` is the plain `run_bench.ps1 -Runs 5`
result. Because a median from five runs taken ten minutes after the baseline
picked up a drift of +-10% on cases this change cannot touch (insertion sort,
map lookup, array indexing), the baseline was rebuilt and the two builds were
then run **interleaved**, baseline and Phase 1 alternately, five rounds each
(`docs/dev/variable-pooling-phase1-ab.csv`). That comparison is the one to
believe:

| case | baseline (ms) | Phase 1 (ms) | speedup | checksum |
| --- | ---: | ---: | ---: | --- |
| fib_rec | 1018 | 868 | 1.17x | match |
| ackermann | 1351 | 1122 | 1.20x | match |
| sub_calls | 808 | 672 | 1.20x | match |
| array_locals | 1529 | 1498 | 1.02x | match |
| ref_params | 984 | 835 | 1.18x | match |
| function calls (benchmark.kbs) | 359 | 310 | 1.16x | - |
| subroutine calls (benchmark.kbs) | 372 | 301 | 1.24x | - |
| recursion (fibonacci 21) (benchmark.kbs) | 27 | 23 | 1.17x | - |
| the other 54 benchmark.kbs cases | | | 0.95x - 1.06x, see below | - |

Every case that makes no call is within +-6% of 1.00x, the noise of the
machine, apart from a few that take under 40 ms, where one millisecond is
3-30% (map lookup 38 -> 34, graphics line 9 -> 10, putslice 4 -> 3). None
moves consistently from round to round.

### Verification

* **Release** (MSVC 2022, `/O2`): builds with no new warnings; CI TestSuite
  (`run_testsuite.ps1`) passed, 1,382 checks; checksums as above.
* **Debug** (`/Od`, asserts on): builds; CI TestSuite passed, 1,382 checks,
  and no assertion fired, so every run's pool had one thread and ended with
  no live `Variable`; `callbench.kbs` printed the five baseline checksums.
* **Watch window**, Debug build in the IDE: a Debug run of the new last
  section of `testsuite_variablewatch.kbs` (`call testrefunset(neverset)`
  with `neverset` never assigned) stepped with F11 shows
  `0 - neverset ?` and `1 - r REF 0 - neverset` on entry,
  `0 - neverset I 5` after `r = 5`, and level 1 gone after the return,
  as the test's comments say. No assertion.
* **AddressSanitizer**: there is no Linux machine here for Valgrind, so MSVC's
  `/fsanitize=address` stood in (a RelWithDebInfo build in a separate folder,
  not part of the repository). `callbench.kbs` printed the five checksums and
  the CI TestSuite passed, with no ASan report. Note what that does and does
  not cover: ASan sees the chunks and everything else on the heap (overruns,
  use after free, double free), but it cannot see a use after free *inside*
  the pool, since a freed `Variable` stays in its chunk until the end of the
  run. The Debug-build live-count assert covers leaks of `Variable`s; there is
  no check for a dangling `Variable*` held across a return. None is held
  today: `getAt()` and `get()` results are used at once and never stored.
* **Not done here**: GCC, Clang, MinGW and Emscripten builds. The code uses
  only standard C++17 and the same `thread_local` free-list pattern
  `DataElement` has used on every target since its pool went in; CI will
  build them when the branch is pushed.

### Still to note for Phase 2

* Phase 1 removed most of the `new Variable()` cost, the smaller part of a
  call. The two `numsyms`-long loops and the slot-table allocation per call
  (section 4) are untouched, so a program with a big symbol table still pays
  almost all of its call overhead. That is Phase 2's job.
* `Interpreter::watchvariable()`'s REF loop bug (section 1) is still there;
  it runs on the interpreter thread, so it does not trip the new assert.

## 7. Phase 2: recurse-level reuse

### What changed

* `Variables` keeps a `std::vector<VariableLevel>`, one entry per call level.
  A `VariableLevel` is the old slot table (`Variable *vars[numsyms]`, NULL
  until used) plus `touched`, a `std::vector<int>` of the slots the level has
  filled. (`VariableLevel` is a struct of its own beside the class because
  moc refuses a nested class in a `Q_OBJECT` class; the member is `vars`
  because `slots` is a Qt keyword.)
* `getAt()`, the only place a `Variable` is made, adds the slot to its
  level's `touched` list. A GLOBAL is made at level 0 and listed there.
* `decreaserecurse()` deletes only the `Variable`s in `touched` (back to the
  Phase 1 pool, with whatever they held), sets those slots back to NULL and
  clears `touched` (`clear()`, so it keeps its capacity). The table stays for
  the next call at the same depth.
* `increaserecurse()` at a depth reached before reuses the table: no
  allocation and no pass over it. Only a new depth allocates and fills a
  table with NULL, as every call used to.
* A call now costs what it uses, not the size of the program's symbol table.
* **Cap:** levels from `keeplevels` up free their table on return and are
  made again next time, exactly as before Phase 2, so one deep recursion does
  not hold its memory for the rest of the run. `keeplevels` is 1,024, or
  fewer for a big symbol table so that the kept tables stay under 2 Mi slots
  (16 MB): 2,097,152 / numsyms when that is smaller, at least 1 (level 0).
  Every level above `keeplevels` is always the last entry of the vector
  (deeper ones have already returned); Debug builds assert it.
* Debug builds also assert, on every reuse, that the level has no `Variable`
  left (a pass over the table, so Debug calls cost O(numsyms) again; Release
  builds skip it).
* `~Variables` frees the kept tables after unwinding every level.
* `Variables::debug()` (the undocumented `debuginfo`) checks for an empty slot
  instead of dereferencing it; it used to crash on any unused slot.

### A fix found on the way: the max-recursion error

`increaserecurse()` did `recurselevel--` when the 1,048,576-level limit was
hit, although it had not incremented. It was left over from older code that
incremented first and then checked (the old comment ended in
`recurselevel++;`). The old code put up with it, leaking one level; Phase 2
cannot, since "the deepest level is the last entry" would be off by one and
a later call would reuse a freed table. It now leaves `recurselevel` alone,
so the error unwinds from the level the program is really at. Checked with a
program that recurses without end inside TRY, twice: both builds catch error
-6 "Maximum levels of recursion exceeded" both times and recurse 3,000 deep
normally afterwards; the Debug build runs it through all the asserts.

### Trap tests

Eighteen new checks at the end of `TestSuite/testsuite_function_include.kbs`,
using `assigned()` so they work whatever the "variable not assigned"
preference is. They pass on the Phase 1 build and on Phase 2:

* a call at a reused depth, one and two levels down, starts with no
  variables and no arrays of its own;
* after an error inside a call caught by the caller's TRY, and after an
  ONERROR handler that returns into the call, the next call starts empty;
* references to a call's own local from the calls it makes, the same in a
  reused level, and a reference passed on through two levels to the main
  program;
* a GLOBAL kept across 50 calls, and a main-program variable a call shadows
  with a local left untouched;
* RETURN from inside FOR and WHILE, then more calls at the same depth;
* recursion 5,000 deep, twice (past the kept levels: made and freed), and a
  shallow call after it that starts empty.

`END` inside a function and an uncaught runtime error both end the run,
where `~Variables` unwinds every level; there is nothing left to reuse, so
they are covered by every program that ends that way.

### Results

Three builds run interleaved (baseline, Phase 1, Phase 2), five rounds
(`docs/dev/variable-pooling-phase2-ab.csv`); speedups are against the
baseline:

| case | baseline (ms) | Phase 1 (ms) | Phase 2 (ms) | Phase 1 | Phase 2 | checksum |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| fib_rec | 982 | 878 | 553 | 1.12x | 1.78x | match |
| ackermann | 1307 | 1086 | 930 | 1.20x | 1.41x | match |
| sub_calls | 798 | 647 | 539 | 1.23x | 1.48x | match |
| array_locals | 1480 | 1459 | 1440 | 1.01x | 1.03x | match |
| ref_params | 955 | 813 | 656 | 1.17x | 1.46x | match |
| function calls (benchmark.kbs) | 358 | 308 | 97 | 1.16x | 3.69x | - |
| subroutine calls (benchmark.kbs) | 349 | 296 | 89 | 1.18x | 3.92x | - |
| recursion (fibonacci 21) (benchmark.kbs) | 26 | 23 | 7 | 1.13x | 3.71x | - |
| the other 54 benchmark.kbs cases | | | | | 0.92x - 1.14x, see below | - |

The benchmark.kbs call lines gain far more than callbench.kbs because
benchmark.kbs has 260 symbols and callbench.kbs 49: the old cost grew with
the symbol table, the new one does not. The cases without calls stay within
noise: the ones furthest out take under 30 ms, where 1 ms is 3-30% (MAT ADD
11 -> 12, putslice 4 -> 3), or are text output lines, which measure nothing
under `-s` (see the Benchmark README).

The same point, on the padded programs from section 4 (Release, three runs
each):

| program | Phase 1 (ms) | Phase 2 (ms) |
| --- | --- | --- |
| fib(30) | 690 688 691 | 548 550 550 |
| fib(30) + 1,000 unused names | 4574 4520 4518 | 555 555 544 |
| sub_calls | 594 597 636 | 573 561 585 |
| sub_calls + 1,000 unused names | 2144 2226 2127 | 574 579 549 |

With Phase 2 the 1,000 extra names cost nothing.

Memory: after `deep(200000)` returns (two locals a level), the process is
back to 83 MB with Phase 1 and 88 MB with Phase 2, below what it was at the
start of the run in both. Recursing to the 1,048,576-level limit peaks at
446 MB with Phase 1 and 500 MB with Phase 2: each level now carries its
`touched` list (one small allocation per new level) beside its table.

The timings were measured before the max-recursion fix above, which only
changes the error path; the final build was checked again with the TestSuite
and the padded programs.

### Verification

* **Release** (final build, with the max-recursion fix): no new warnings;
  CI TestSuite passed, 1,400 checks (1,382 + the 18 new ones);
  `run_bench.ps1 -Runs 5 -Baseline` against the Phase 0 baseline
  (`docs/dev/variable-pooling-phase2.csv`): every checksum matches, fib_rec
  1.87x, ackermann 1.43x, sub_calls 1.53x, array_locals 1.04x, ref_params
  1.42x, benchmark.kbs function/subroutine calls 3.80x/4.12x, recursion 3.86x.
* **Debug**: CI TestSuite passed, 1,400 checks, and no assertion fired (every
  reused level empty, levels in step, one thread per pool, no live Variable
  at release); `callbench.kbs` printed the five baseline checksums; the
  endless-recursion program ran to the limit twice and recovered.
* **AddressSanitizer** (MSVC, as in Phase 1): `callbench.kbs` checksums,
  CI TestSuite 1,400 passes, `deep(200000)` and the 1,000-name fib program,
  with no ASan report. The tables and `touched` lists are ordinary heap
  memory, so unlike the Phase 1 pool ASan does see them: a reused table freed
  too early or read past its end would have been reported.
* **The trap tests** also pass on the Phase 1 build, so they test behaviour
  that did not change.
* **Not done here**: GCC, Clang, MinGW and Emscripten. Standard C++17 only
  (`std::vector`, `assert`), no `#ifdef`. CI builds them on push (Phase 3).

### Known problems left alone

* `UNASSIGN` of a variable that has never been used crashes BASIC-256
  (access violation in `Variables::unassign()`, which dereferences the empty
  slot). It does so on the baseline too; Phase 2 does not change it. A
  one-line fix (`if (v)`) is possible but is outside this work.
* `Interpreter::watchvariable()`'s REF loop bug (section 1).

## 8. Phase 3: verification on every platform

### CI

`v2.4.Alpha` at 0d8ab0b (Phases 0-2) was pushed on 2026-12-18. CI run
50181780537 passed every job: Windows (MSVC), Linux x86_64 (GCC), Linux
ARM64 (GCC), macOS Apple Silicon and Intel (Clang), both WASM jobs
(Emscripten 5.0.5, and the all-flags-off rehearsal) and the language
metadata check. Each desktop job runs the CI TestSuite (including the 18
Phase 2 trap tests) and the original examples list. There is no MinGW job in
CI, so MinGW was not built.

### Benchmarks, Windows (MSVC Release)

Baseline (290b4a3: f4139a8 plus the benchmark files), Phase 1 (391f7a1) and
Phase 2 (0d8ab0b) run interleaved, five rounds, median of the five
(`docs/dev/variable-pooling-phase3-windows.csv`, every run listed). Nothing
else ran on the machine: an earlier pass done while a headless browser was
busy gave the same medians with twice the spread, and was discarded.

| Benchmark | Baseline (ms) | Phase 1 (ms) | Phase 2 (ms) | Speedup | Checksum match |
| --- | ---: | ---: | ---: | ---: | --- |
| fib\_rec | 984 | 843 | 559 | 1.76x | yes (832040) |
| ackermann | 1318 | 1097 | 934 | 1.41x | yes (2045) |
| sub\_calls | 803 | 639 | 552 | 1.45x | yes (997265741) |
| array\_locals | 1483 | 1446 | 1456 | 1.02x | yes (59999580) |
| ref\_params | 979 | 815 | 671 | 1.46x | yes (123047480) |
| function calls (benchmark.kbs) | 366 | 313 | 100 | 3.66x | - |
| subroutine calls (benchmark.kbs) | 356 | 296 | 91 | 3.91x | - |
| recursion, fibonacci 21 (benchmark.kbs) | 26 | 24 | 7 | 3.71x | - |
| existing cases (the other 54) | | | | 0.92x-1.14x | - |

The checksums are also the ones in the Phase 0 baseline file. The 54 cases
with no calls sit within noise; the ones furthest out take under 20 ms, where
1 ms is 5-25% (string search 4 -> 5, putslice 5 -> 4, MAT INV 11 -> 12).
These numbers agree with the Phase 2 measurements in section 7 to within 3%.

`array_locals` gains little because its time goes into making and freeing
the 1,000-element local array of every call (a `std::vector` inside the
`DataElement`), which neither phase touches.

### Benchmarks, Linux

There is no Linux machine here, so the same comparison ran in GitHub Actions
(run 50277095692): a temporary workflow on a throwaway branch built the
three commits one after another in one checkout (`git checkout <commit> --
src`, then `cmake --build`; Variables.cpp was recompiled each time) with
the CI build scripts (GCC, Qt 6.12.1) and ran `run_bench.sh` interleaved,
five rounds, `QT_QPA_PLATFORM=offscreen`. Medians are in
`docs/dev/variable-pooling-phase3-linux-x86_64.csv` (ubuntu-22.04) and
`...-linux-arm64.csv` (ubuntu-24.04-arm). Every checksum matches on both.

| Benchmark | x86_64 base / P1 / P2 (ms) | x86_64 speedup | ARM64 base / P1 / P2 (ms) | ARM64 speedup | Checksum match |
| --- | --- | ---: | --- | ---: | --- |
| fib\_rec | 994 / 896 / 808 | 1.23x | 766 / 662 / 492 | 1.56x | yes |
| ackermann | 1417 / 1173 / 1205 | 1.18x | 1157 / 903 / 833 | 1.39x | yes |
| sub\_calls | 845 / 771 / 757 | 1.12x | 615 / 544 / 500 | 1.23x | yes |
| array\_locals | 2143 / 2087 / 2202 | 0.97x | 1306 / 1317 / 1378 | 0.95x | yes |
| ref\_params | 1052 / 987 / 964 | 1.09x | 763 / 699 / 634 | 1.20x | yes |
| function calls (benchmark.kbs) | 280 / 267 / 153 | 1.83x | 218 / 203 / 89 | 2.45x | - |
| subroutine calls (benchmark.kbs) | 266 / 255 / 141 | 1.89x | 212 / 195 / 83 | 2.55x | - |
| recursion, fibonacci 21 | 22 / 20 / 11 | 2.00x | 17 / 15 / 6 | 2.83x | - |
| existing cases (others, 20 ms and up) | | 0.92x-1.10x, and see below | | 0.89x-1.05x | - |

The gains are smaller than on Windows, mostly in Phase 1: glibc's `malloc`
is cheaper for small blocks than the MSVC heap, so pooling `Variable` saves
less. Phase 2's gain (no work per unused symbol) holds on both.

Two results are not noise; each is the same in all five rounds:

* **array_locals is 3-6% slower with Phase 2 on Linux** (x86_64 2202 vs
  2087 ms for Phase 1, ARM64 1378 vs 1317), while on Windows it is level
  (1456 vs 1446). The case is dominated by making and freeing a
  1,000-element local array per call; Phase 2 changes when and in what order
  a level's Variables go back, which glibc seems to like less here. Not
  profiled (no Linux machine). A small regression on one case, against
  1.1-2.8x gains on the call cases.
* **string concatenation (grow by one) is 2.4x faster on Linux x86_64 from
  Phase 1 on** (1,500 -> 620 ms; ARM64 and Windows unchanged). The string
  code does not touch `Variable`, so this is an allocator side effect (with
  `Variable` no longer coming from `malloc`, the growing string can likely
  be extended in place), not a change in what runs.

### Examples compared with 2.3.3

Every `.kbs` under `Examples/` and `DemoWASM/` (284 programs) ran headless
(`basic256 -s`, empty stdin, 10 s limit, each build in its own copy of the
folders) under four builds: the 2.3.3 Windows release twice, the
pre-pooling baseline, and Phase 2. A program's stdout, stderr and exit status
were compared.

* 275 programs: identical under all four builds. 104 of them finish within
  the limit: 71 normally, 33 with the same error as 2.3.3 (most stop at
  `INPUT not supported in --silent mode`; a few old `testing/` programs end
  in an error on purpose or have always failed, such as `test_slice` and
  `global_array_test`, which do not compile in 2.3.3 either). The other 171
  are animations and games still running at 10 s with no error, which is all
  the comparison can say about them.
* 7 programs: 2.3.3 differs from itself between two runs, because they print
  random numbers or fetch a web page (`function_randint` in both folders,
  `dice`, `random_one`, `binaryfileio`, `netgethomepage`, `netgoogle`).
  Their Phase 2 output has the same form; `dice` differs only in FFmpeg's
  decoder log lines on stderr.
* 2 programs: `particles_records` in both folders. It uses `TYPE`, which
  2.3.3 does not have (compile error); the baseline and Phase 2 both run it.
  Not a pooling difference.
* `BarnsleyFern` takes about 9 s under every build (9.3 s 2.3.3, 9.4 s
  baseline, 8.9 s Phase 2, timed alone), so it falls either side of the 10 s
  limit from run to run. Not a difference.

Under `-s` nothing is drawn, so graphics output was not compared.

**No difference comes from the pooling work.**

### WASM: memory across repeated runs

The CI WASM artifact of run 50181780537 was served locally with the
COOP/COEP headers and driven in headless Chromium (Playwright). The program
arrived through `?src=`, ran once on load, and was then run again with the
Run button, with the IDE left open:

    function deep(n)            # 30 x deep(2000), a local DIM on every level
    dim a(100) ...              # then 100,000 CALLs of a one-line subroutine

It printed the right sum (60030000) every time, with no console error.

The wasm memory is 512 MB at start and may grow to 4 GB; it stayed at
512 MB throughout, so the size alone says nothing. Before each run the test
therefore called the module's `malloc` for 64 MB and noted where the block
landed (then freed it), and counted the free 1 MB blocks below 480 MB.
Memory that stays behind after a run pushes the first up and the second down.

| program, build | 64 MB block, run 1 -> 40 | free 1 MB blocks, run 1 -> 40 |
| --- | --- | --- |
| recursion (deep 4000, no array), Phase 2 | +7.9 MB | 453 -> 445 |
| same, pre-pooling build (f4139a8, CI run 49354511334) | +7.8 MB | 453 -> 445 |
| loop only, no calls, either build | no change | no change |
| 100,000 CALLs, no recursion, Phase 2 | no change | - |

So about 200 KB stays behind after every run of a program that recurses,
and it does so **just the same before the pooling work**: Phase 1's pool
(released by `~Variables` on the interpreter thread) and Phase 2's kept
levels add nothing to it. Calls without recursion leave nothing. The amount
barely depends on the depth (about 145 KB a run for deep(1000), 210 KB for
deep(4000), with or without the local array), so it is not one block per
level. The cause was not found; `Interpreter` lives for the whole session
(`RunController` makes it once), and its `forstacklevel` vector is only
resized to the deepest level, so it is not that. It was measured only in
the browser.

### Risks, and what is left undone

* **Pre-existing:** the WASM per-run memory loss after recursion above
  (about 200 KB a run; a user would have to rerun a recursive program
  thousands of times in one tab to notice). Worth its own investigation.
* **Pre-existing:** `UNASSIGN` of a never-used variable crashes, and
  `watchvariable()` follows a REF with the wrong index (sections 1 and 7).
* **Phase 2 memory:** recursing to the 1,048,576-level limit peaks at
  500 MB against 446 MB with Phase 1 (section 7). Up to
  `keeplevels = min(1024, 2Mi / numsyms)` levels stay allocated until the
  run ends; they are freed with `Variables` when it ends.
* **Phase 1 pool:** `thread_local` and released from `~Variables`. It
  relies on `Variables` being made and deleted on the interpreter thread,
  which the debug asserts check. A change that moved either to another
  thread would be caught in a Debug build, not in Release.
* **Linux:** `array_locals` 3-6% slower with Phase 2 (see above).
* **Not done:** any MinGW build (there is no MinGW job in CI).

### Ready for v2.4.Beta?

Behaviour is unchanged on every check: CI on all platforms, checksums, 284
examples against 2.3.3, the trap tests, and repeated WASM runs that end
the same as the pre-pooling build. In my view the three commits (290b4a3,
391f7a1, 0d8ab0b) can move to `v2.4.Beta`, by cherry-pick since alpha and
beta differ in the version files. The only performance cost found is the
small `array_locals` regression on Linux.
