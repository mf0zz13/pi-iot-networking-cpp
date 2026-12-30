# From a command to a checked program: g++, warnings, CMake and check.sh

**Where we are.** In lesson 2 you compiled `hello_pi` with a command that you copied, and nobody looked over your shoulder. This lesson takes the command apart and adds the flags that were missing. Then it gives you two helpers for every module: CMake, which types the commands for you, and the course's own checker.

## Every program has three channels and an exit code

When the shell starts a program, it connects three text channels. When the program ends, it hands back one small number.

```text
                +------------+
 arguments ---> |            | ---> standard output (results)
                |  program   |
 standard  ---> |            | ---> standard error (problems)
 input          +------------+
                      |
                      v
                 exit code  0 = worked, not 0 = did not
```

Both output channels normally end up on your screen. They are separate so that you can send them to different places:

| You type | Effect |
|---|---|
| `prog > file` | standard output goes to a file, replacing it |
| `prog 2> file` | standard error goes to a file |
| `prog < file` | standard input comes from a file |
| `a \| b` | output of `a` becomes the input of `b`; this is a **pipe** |
| `echo $?` | show the exit code of the last command |

> **Key term — exit code:** the number `main` returns, from 0 to 255. Zero means success. Scripts, and later the Pi's own service manager, decide what to do next by looking at it.

## See it in C++

`demos/greet.cpp` uses the arguments, both outputs and the exit code:

```cpp
// Shows the three ways a program talks to the terminal that started it:
// its arguments come in; its output and its exit code go back.
#include <iostream>
#include <string>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: greet NAME\n";  // problems go to standard error
    return 2;                            // 2: you called me wrongly
  }
  const std::string name = argv[1];
  std::cout << "Hello, " << name << "\n";  // results go to standard output
  return 0;                                // 0: it worked
}
```

- `argc` is the number of arguments and `argv` holds them as C strings. `argv[0]` is the program's own name, so one real argument means `argc` is 2.
- `std::cerr` writes to standard error. The usage message is not a result, so it must not end up in a file of results.
- `return 2` is a common convention for "you called me wrongly". `1` is common for "I tried and it failed".

> **Coming from C#:** `Main(string[] args)` leaves out the program name, so your first argument there is `args[0]`. Here it is `argv[1]`.

## Compile it, piece by piece

At the end of lesson 2 you were in `~/bench`, and a new login starts in your home folder. So first go to the folder where the commands of the course start:

```sh
cd ~/course/code
```

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g m01-pi-bench/demos/greet.cpp -o /tmp/greet
```

| Piece | Meaning |
|---|---|
| `g++` | the GNU C++ compiler |
| `-std=c++20` | use the C++20 language rules |
| `-Wall -Wextra -Wpedantic` | warn about suspicious code |
| `-g` | store line numbers and variable names, for the tools in lesson 6 |
| `-o /tmp/greet` | the name of the finished program |

Here is why the course always turns the warnings on. Someone types `=` instead of `!=`, so the line reads `if (argc = 2)`. Without the three `-W` flags, the compiler says nothing at all. With them:

```text
/tmp/greet_bad.cpp:7:12: warning: suggest parentheses around
  assignment used as truth value [-Wparentheses]
    7 |   if (argc = 2) {
      |       ~~~~~^~~
```

(The first line is wrapped here to fit a phone.) You get the file, the line, the column, and a mark under the problem. The program was still built, and it is wrong: it prints the usage text whatever you type.

> **Common mistake:** Treating a warning as noise, because the program was built anyway. The compiler is pointing at a line that it believes you did not mean.

## Run it

```text
pi@sentinel:~/course/code $ /tmp/greet Ada
Hello, Ada
pi@sentinel:~/course/code $ echo $?
0
pi@sentinel:~/course/code $ /tmp/greet
usage: greet NAME
pi@sentinel:~/course/code $ echo $?
2
pi@sentinel:~/course/code $ /tmp/greet Ada > /tmp/out.txt
pi@sentinel:~/course/code $ cat /tmp/out.txt
Hello, Ada
```

Now run `/tmp/greet > /tmp/out.txt`. The usage line still appears on the screen, and the file is empty. The two channels really are separate.

## CMake: write the command down once

Typing that compiler command is fine for one file. For a project, **CMake** reads a short description, `CMakeLists.txt`, and produces the commands for you. This is a complete one for a single program:

```text
cmake_minimum_required(VERSION 3.16)
project(bench CXX)
set(CMAKE_CXX_STANDARD 20)
add_executable(greet greet.cpp)
target_compile_options(greet PRIVATE -Wall -Wextra -Wpedantic -g)
```

It says: which CMake version you need, the project's name and language, the C++ version, one program and its source file, and that program's flags. Using it takes two steps. Try them on this module's folder:

```sh
cmake -S m01-pi-bench -B build/m01
```

```sh
cmake --build build/m01 -j2
```

The first step reads the folder after `-S` (source) and prepares the folder after `-B` (build). It has worked if its last line starts with `-- Build files have been written to`. The second step compiles. It counts up to `[100%]` and takes about half a minute the first time. After that it compiles only what has changed.

The finished programs are now in `build/m01`. Try one:

```text
pi@sentinel:~/course/code $ ./build/m01/greet Ada
Hello, Ada
```

You can delete `build` whenever you like, because everything in it can be made again. If the first step says `The source directory … does not exist`, you are not in `~/course/code`.

`m01-pi-bench/CMakeLists.txt` itself is shorter than the example. Its line `include(../cmake/Course.cmake)` pulls in rules that all modules share: the same C++ version and warnings, and one program for every `.cpp` file. So you never write a build file for a lab. A lab program gets `lab_` in front of its name. This module's lab is called `picat`, so your version of it is `build/m01/lab_picat`.

> **Pi 4B limit:** The Pi has four cores, but each compiler process needs its own memory, sometimes several hundred megabytes. `-j2` means two at a time. That keeps a 2 GB Pi from running out.

## check.sh: is my lab finished?

Every lab has a starter with gaps, and tests that say what is missing. This script does the two CMake steps for you, in a build folder of its own, and then runs the tests on your code in `m01-pi-bench/lab/starter`:

```sh
./check.sh 01
```

**The first time it prints nothing for about half a minute**, because it is compiling. The lab is untouched, so it fails now, and it should. Part of the output:

```text
...
  FAIL  an unknown option prints the usage line, copies nothing, exit code 2
        standard error is wrong. It said:
        picat is not finished: TODO 4: copy every name
        expected:
        usage: picat [FILE...]
...
0/14 passed
...
0% tests passed, 1 tests failed out of 1
```

Each failure names the behaviour, what your program did, and what was expected. If the code does not compile, you get the compiler's errors instead, and the words `BUILD FAILED`.

The two counts at the end measure different things. The tests are run by **ctest**, a helper that comes with CMake. It counts test *programs*, and this module has one. That program makes 14 checks, and `0/14 passed` is its own count. Follow that number while you work.

When everything passes, the single checks are not listed. This is the reference solution, which you can test at any time:

```text
pi@sentinel:~/course/code $ ./check.sh 01 solution
...
1/1 Test #1: test_picat .......................   Passed    0.14 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.14 sec
14/14 passed
```

There is a third form, `SAN=1 ./check.sh 01`. It tests your code with the memory checkers that you meet in lesson 6.

> **Common mistake:** Trying the program by hand after the tests and wondering why it behaves like yesterday's. The script has a build folder of its own and never touches `build/m01`. So there are two copies of your program, and each is as new as its own last build. For the one in `build/m01`, that is your `cmake --build` line.

> **On the bench:** Run `./check.sh 01` on the Pi now. A failing test run proves that the compiler, CMake and the course files all work. The breadboard stays in its bag.

## Check yourself

1. You run `./build/m01/greet > log.txt` and see `usage: greet NAME` on the screen. Why is it not in `log.txt`?

<details><summary>Answer</summary><code>&gt;</code> moves standard output only. The usage line was written with <code>std::cerr</code>, so it went to standard error, which is still the screen.</details>

2. A script must know whether your program succeeded. What should it look at: the text or the exit code?

<details><summary>Answer</summary>The exit code. Text is for people and its wording changes. Zero for success is a convention that almost every Linux program follows.</details>

3. You changed one file. Which of the two CMake commands do you repeat?

<details><summary>Answer</summary>Only <code>cmake --build build/m01 -j2</code>. It recompiles what changed.</details>

## Recap

- A program gets arguments and standard input. It gives back standard output, standard error and an exit code.
- Always compile with warnings on, and read them.
- `cmake` builds a module, and `./check.sh NN` tells you whether its lab is done.

You have used "standard output" as if it were a place. In the next lesson you find out what it really is: a small number that the kernel understands.
