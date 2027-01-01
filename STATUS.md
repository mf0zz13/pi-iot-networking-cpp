# Status, 30 December 2026

**Software ready:** modules 01, 02, 03, 04, 05, 06, 07, 08, 09 and 10. All of them passed the ready gate and are published. These checks still wait for the wired bench: 01-W01 to 01-W16, 02-W01 to 02-W16, 03-W01 to 03-W55, 04-W01 to 04-W16, 05-W01 to 05-W32, 06-W01 to 06-W26, 07-W01 to 07-W27, 08-W01 to 08-W27, 09-W01 to 09-W28 and 10-W01 to 10-W12. The first steps of module 01 on a freshly written card (Imager, first start, first login) have not been tried either.

**Written:** modules 01-22: every lab builds, starters fail and solutions pass.

The work continues with Hermes: see `hermes/README.md`. The list below is also in `hermes/BACKLOG.json`, in working order.

**Left to do**

1. Module 23, "prove it": the code is complete and all 5 test programs pass; five lessons and `lab.md` are written. Missing: `tutorial.md`, `lab-review.md`, `quiz.json`, `meta.json`. Then a student run and a review.
2. Module 20: independent review unfinished. A use-after-free in `field_node.cpp` is fixed and has a test, but the lessons, tutorial and walkthrough have not been checked against that change. The quiz is too easy to guess (10 of 12 without reading).
3. Module 22: independent review unfinished. All tests pass after the reviewer's edits; `qa/reviews/m22.json` does not exist.
4. Final reading test for modules 13, 14, 15, 16, 20 and 22.
5. Small points from the final readers: module 04 uses `offsetof`, `std::endian`, `std::is_signed_v` and `std::invalid_argument` without teaching them; module 17 questions 8 and 11 and module 21 question 8 rest on inference; module 19 lesson 2 cites an ICMP code that module 18 does not list.
6. **Nothing has run on wired hardware.** The software tests of modules 01, 02, 03, 04, 05, 06, 07, 08, 09 and 10 have run on the bench Pi with pretend pins, nothing else. Check first: the wiring in modules 03 and 05, `i2cdetect` output, the router steps in module 19 lesson 5 (with a screen and keyboard attached), and the service and update steps in module 21.

<!-- hardware status: begin. hermes/scripts/wired.py writes this block, nobody edits it -->

**Hardware: NOT verified.** Verified on the real hardware: 0 of 23 modules.

| Module | On the real hardware |
|---|---|
| 01 | NOT verified. wired checks: 16 waiting |
| 02 | NOT verified. wired checks: 16 waiting |
| 03 | NOT verified. wired checks: 55 waiting |
| 04 | NOT verified. wired checks: 16 waiting |
| 05 | NOT verified. wired checks: 32 waiting |
| 06 | NOT verified. wired checks: 26 waiting; ordinary tests on the bench Pi: out of date; bench verdict: out of date |
| 07 | NOT verified. wired checks: 27 waiting; ordinary tests on the bench Pi: out of date; bench verdict: out of date |
| 08 | NOT verified. wired checks: 25 waiting; ordinary tests on the bench Pi: out of date; bench verdict: out of date |
| 09 | NOT verified. wired checks: 28 waiting; ordinary tests on the bench Pi: out of date; bench verdict: out of date |
| 10 | NOT verified. wired checks: 12 waiting; ordinary tests on the bench Pi: out of date; bench verdict: out of date |
| 11 | NOT verified. no record yet |
| 12 | NOT verified. no record yet |
| 13 | NOT verified. no record yet |
| 14 | NOT verified. no record yet |
| 15 | NOT verified. no record yet |
| 16 | NOT verified. no record yet |
| 17 | NOT verified. no record yet |
| 18 | NOT verified. no record yet |
| 19 | NOT verified. no record yet |
| 20 | NOT verified. no record yet |
| 21 | NOT verified. no record yet |
| 22 | NOT verified. no record yet |
| 23 | NOT verified. no record yet |

<!-- hardware status: end -->
