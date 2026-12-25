# Status, 24 December 2026

**Ready:** modules 01-22: written, every lab builds, starters fail and solutions pass.

The work continues with Hermes: see `hermes/README.md`. The list below is also in `hermes/BACKLOG.json`, in working order.

**Left to do**

1. Module 23, "prove it": the code is complete and all 5 test programs pass; five lessons and `lab.md` are written. Missing: `tutorial.md`, `lab-review.md`, `quiz.json`, `meta.json`. Then a student run and a review.
2. Module 20: independent review unfinished. A use-after-free in `field_node.cpp` is fixed and has a test, but the lessons, tutorial and walkthrough have not been checked against that change. The quiz is too easy to guess (10 of 12 without reading).
3. Module 22: independent review unfinished. All tests pass after the reviewer's edits; `qa/reviews/m22.json` does not exist.
4. Final reading test for modules 13, 14, 15, 16, 20 and 22.
5. Small points from the final readers: module 04 uses `offsetof`, `std::endian`, `std::is_signed_v` and `std::invalid_argument` without teaching them; module 10 quiz question 4 (SO_REUSEADDR) is not answered in its text; module 17 questions 8 and 11 and module 21 question 8 rest on inference; module 19 lesson 2 cites an ICMP code that module 18 does not list.
6. **Nothing has run on a real Raspberry Pi.** Check first: the wiring in modules 03 and 05, `i2cdetect` output, the router steps in module 19 lesson 5 (with a screen and keyboard attached), and the service and update steps in module 21.
