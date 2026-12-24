# From the terminal to a checked program: g++, warnings, CMake and check.sh

**Where we are.** In lesson 1 you logged into the Pi and compiled `hello_pi` by copying one long command. It worked, but you could not have written it yourself. This lesson takes that command apart, and gives you the tools you will use in every module: the terminal, the compiler, CMake and the course's own checker.

## The terminal is a conversation

You type the name of a program, then its **arguments**, separated by spaces. The program runs, prints something, and the prompt comes back. The program that reads your typing is called the **shell**.

These commands are enough for the whole module:

| Command | What it does |
|---|---|
| `pwd` | print the folder you are in |
| `ls`, `ls -l` | list files; `-l` adds size, owner and date |
| `cd course/code`, `cd ..`, `cd` | go into a folder, up one level, back home |
| `mkdir bench` | make a folder |
| `cp a b`, `mv a b`, `rm a` | copy, move or rename, delete (there is no recycle bin) |
| `cat file` | print a whole file |
| `less file` | page through a file; `q` leaves |
| `nano file` | edit a file; Ctrl-O then Enter saves, Ctrl-X leaves |

Keys worth learning today: **Tab** completes a name, **up arrow** brings back an earlier command, **Ctrl-C** stops a running program.

Paths starting with `/` begin at the top of the disk: `/tmp/hello_pi`. Paths without it begin where you are now. `~` is your home folder, `.` is the current folder and `..` the one above it. To run a program in the current folder you type `./name`, because the shell looks for bare names only in the system's own folders.

You can also edit on your laptop with VS Code and its Remote-SSH extension. The files stay on the Pi. Use whichever you like; the course only shows commands.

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

Both output channels normally end up on your screen. They are separate so you can send them to different places:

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

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    m01-pi-bench/demos/greet.cpp -o /tmp/greet
```

The `\` at the end of a line means "the command goes on". You can also type it all on one line.

| Piece | Meaning |
|---|---|
| `g++` | the GNU C++ compiler |
| `-std=c++20` | use the C++20 language rules |
| `-Wall -Wextra -Wpedantic` | warn about suspicious code |
| `-g` | store line numbers and variable names, for the tools in lesson 5 |
| `-o /tmp/greet` | the name of the finished program |

> **Common mistake:** Treating a warning as noise, because the program was still built. The compiler is pointing at a line it believes you did not mean.

Here is why the course always turns warnings on. Someone types `=` instead of `==` or `!=`, so the line in `greet.cpp` reads `if (argc = 2)`. Without the warning flags the compiler says nothing at all. With them:

```text
/tmp/greet_bad.cpp:7:12: warning: suggest parentheses around
  assignment used as truth value [-Wparentheses]
    7 |   if (argc = 2) {
      |       ~~~~~^~~
```

(The first line is wrapped here to fit a phone.) File, line, column, and a caret under the problem. The program was still built, and it is wrong: it prints the usage text whatever you type.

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

```text
pi@sentinel:~/course/code $ cmake -S m01-pi-bench -B build/m01
pi@sentinel:~/course/code $ cmake --build build/m01 -j2
```

The first step reads the folder after `-S` (source) and prepares the folder after `-B` (build). The second compiles whatever has changed since last time. The finished programs are now in `~/course/code/build/m01`: try `./build/m01/greet Ada`. You can delete `build` whenever you like, because everything in it can be made again.

If you open `m01-pi-bench/CMakeLists.txt`, you will find something shorter than the example. Its `include(../cmake/Course.cmake)` line pulls in rules that all modules share: the same C++ version and warnings, and one program for every `.cpp` file. So you never write a build file for a lab. The shared rules also have two switches, which you set with `-D` in the first step:

| Switch | Default | Other value |
|---|---|---|
| `LAB` | `starter`: build your version of the lab | `-DLAB=solution`: build the reference solution |
| `SAN` | `OFF` | `-DSAN=ON`: add the memory checkers from lesson 5 |

A lab program gets `lab_` in front of its name. This module's lab is called `picat`, so your version of it is `build/m01/lab_picat`.

> **Pi 4B limit:** The Pi has four cores, but each compiler process needs its own memory, sometimes several hundred megabytes. `-j2` means two at a time. That keeps a 2 GB Pi from running out.

## check.sh: is my lab finished?

Every lab has a starter with gaps, and tests that say what is missing. `./check.sh 01` does the two CMake steps for you, in a build folder of its own, and then runs the tests on your code in `m01-pi-bench/lab/starter`. The lab is untouched, so it fails now. Part of the output:

```text
pi@sentinel:~/course/code $ ./check.sh 01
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

Each failure names the behaviour, what your program did, and what was expected. If the code does not compile, you get the compiler's errors instead.

The two counts at the end measure different things. The tests are run by **ctest**, a helper that comes with CMake. It counts test *programs*, and this module has one. That program makes 14 checks, and `0/14 passed` is its own count. Follow that number while you work.

When everything passes, the single checks are not listed. This is the reference solution, which you can test at any time:

```text
pi@sentinel:~/course/code $ ./check.sh 01 solution
...
1/1 Test #1: test_picat .......................   Passed    0.06 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.06 sec
14/14 passed
```

The third form is `SAN=1 ./check.sh 01`, which tests your code with the memory checkers from lesson 5.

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
