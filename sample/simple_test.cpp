/****************************************************************************
 Copyright (c) 2017 ko jung hyun
 
 Permission is hereby granted, free of charge, to any person obtaining a copy
 of this software and associated documentation files (the "Software"), to deal
 in the Software without restriction, including without limitation the rights
 to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:
 
 The above copyright notice and this permission notice shall be included in
 all copies or substantial portions of the Software.
 
 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 THE SOFTWARE.
 ****************************************************************************/
// Shows the four things you need most :
//   1. AssignTask : run a function, a member function or a lambda
//   2. SubmitTask : get the return value or the exception of a task
//   3. AssignLoop : do the same work for every element of an array
//   4. Wait for the tasks and stop the pool

#include <cstddef>
#include <cstdio>
#include <future>
#include <stdexcept>
#include <vector>

#include "KoThreadPool.hpp"

namespace {

void PrintSum(int a, int b) { std::printf("  %d + %d = %d\n", a, b, a + b); }

class Greeter
{
public:
    void Greet(const char* name) const { std::printf("  hello, %s\n", name); }
};

bool IsPrime(int value) {
    for (int i = 2; i * i <= value; ++i) {
        if (value % i == 0) {
            return false;
        }
    }
    return value >= 2;
}

// Counts the prime numbers in begin <= n < end.
int CountPrimes(int begin, int end) {
    if (begin > end) {
        throw std::invalid_argument("begin is larger than end");
    }
    int count = 0;
    for (int n = begin; n < end; ++n) {
        count += IsPrime(n) ? 1 : 0;
    }
    return count;
}

// 1. Run tasks that return nothing. The order of the output can change.
void RunTasks(KoThreadPool& tpool) {
    std::printf("1. AssignTask\n");
    const Greeter greeter;

    tpool.AssignTask(PrintSum, 1, 2);                      // function, arguments...
    tpool.AssignTask(&Greeter::Greet, &greeter, "world");  // member function, object, arguments...
    tpool.AssignTask([] { std::printf("  hello from a lambda\n"); });

    // greeter is used by a task, so wait before it is destroyed.
    tpool.WaitAllWorkDone();
}

// 2. Divide the work into parts, and add up the results.
int CountPrimesInParallel(KoThreadPool& tpool, int end) {
    std::printf("2. SubmitTask\n");
    const int part = 10000;

    std::vector<std::future<int>> futures;
    for (int begin = 0; begin < end; begin += part) {
        const int part_end = begin + part < end ? begin + part : end;
        futures.push_back(tpool.SubmitTask(CountPrimes, begin, part_end));
    }

    int total = 0;
    for (auto& future : futures) {
        total += future.get();  // waits until this part is done
    }
    std::printf("  %d prime numbers below %d\n", total, end);

    // An exception thrown by a task arrives here.
    try {
        tpool.SubmitTask(CountPrimes, 10, 0).get();
    } catch (const std::invalid_argument& e) {
        std::printf("  error in a task : %s\n", e.what());
    }
    return total;
}

// 3. Calculate every element of an array. Each index is used by one thread only, so no lock is needed.
std::vector<int> Squares(KoThreadPool& tpool, std::size_t count) {
    std::printf("3. AssignLoop\n");
    std::vector<int> squares(count);

    tpool.AssignLoop(0, squares.size(), [&squares](std::size_t i) {
        squares[i] = static_cast<int>(i * i);
    });
    tpool.WaitAllWorkDone();

    std::printf("  the last of %zu squares is %d\n", squares.size(), squares.back());
    return squares;
}

} // namespace

int main() {
    KoThreadPool tpool;
    if (!tpool.InitThreadPool()) {  // one worker for each hardware thread. InitThreadPool(4) : 4 workers
        std::fprintf(stderr, "cannot start the thread pool\n");
        return 1;
    }

    RunTasks(tpool);
    const int primes = CountPrimesInParallel(tpool, 100000);
    const std::vector<int> squares = Squares(tpool, 1000);

    // 4. Runs the remaining tasks, then stops the workers. The destructor does the same.
    //    TerminateImmediately() discards the tasks that have not started yet.
    tpool.TerminateGracefully();

    const bool ok = primes == 9592 && squares.back() == 998001;
    std::printf("%s\n", ok ? "all work done" : "wrong result");
    return ok ? 0 : 1;
}
