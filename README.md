
# KoThreadPool #

### What ###

simple thread pool library for c++  

KoThreadPool runs your tasks on a fixed number of worker threads. Worker threads are created
once and reused, so you do not need to create a thread for every task. Tasks wait in a single
FIFO queue, and each idle worker takes the next one.

- **Header only** : just include `include/KoThreadPool.hpp`. No dependencies other than the
  C++ standard library.
- **C++17 or later**
- **Any callable** : pass a function and its arguments directly, or use a lambda.
    - free function : `tpool.AssignTask(func, 1, 2);`
    - member function : `tpool.AssignTask(&MyClass::Work, &obj, 1, 2);`
    - lambda : `tpool.AssignTask([&obj, n]{ obj.Work(n); });`

  Arguments are copied or moved, like `std::thread`. Use `std::ref()` to pass a reference.
  Use a lambda for overloaded functions.
- **Wait for completion** : `WaitAllWorkDone()` blocks until all assigned tasks are done,
  including tasks assigned by running tasks. No task count is needed.
- **Two ways to stop** : `TerminateGracefully()` runs all remaining tasks first,
  `TerminateImmediately()` discards the tasks that have not started yet. Running tasks are always completed.
- **Exception safe workers** : an exception thrown by a task does not stop the worker.
  The last one is available through `GetLastTaskException()`.

Tasks do not return a value. If you need a result, store it from inside the task or use
`std::promise`.

### Usage ###

see sample directory

```cpp

MyClass myclass; // Assume that MyClass has the following member functions:
                 // void MyThreadWork1(), void MyThreadWork2(int,int,int)
void MyThreadWork() ; // Let's assume there is a free function 

// ------------ Then you can use this library like this ------------
KoThreadPool tpool;
tpool.InitThreadPool(); 
//tpool.InitThreadPool(4); //explicit thread worker count 

//assign your work.
tpool.AssignTask(MyThreadWork);                              //free function
tpool.AssignTask(&MyClass::MyThreadWork2, &myclass,1,1,1);   //member function with arguments
tpool.AssignTask([&myclass]{ myclass.MyThreadWork1(); });    //lambda

//wait until all assigned works are done.
//or you can call "TerminateImmediately()" here to exit program. 
tpool.WaitAllWorkDone(); // --> blocking call. 

//At the end of the program, exit the thread pool.
tpool.TerminateGracefully(); //wait until all work done
//tpool.TerminateImmediately(); //discard pending works

```

### Note: assigning tasks from another thread ###

`WaitAllWorkDone()` waits for the tasks that have been assigned so far. It cannot know about
tasks that will be assigned later. If another thread assigns tasks, make sure that thread has
finished assigning **before** calling `WaitAllWorkDone()`.

```cpp
std::thread producer([&]{
    // ... takes some time ...
    tpool.AssignTask([]{ /* work */ });
});

producer.join();          // 1. wait until all tasks are assigned
tpool.WaitAllWorkDone();  // 2. wait until all assigned tasks are done
```

If `WaitAllWorkDone()` is called before `producer.join()`, it may return before the
producer's task is assigned.

Tasks assigned from inside a running task need no special care; `WaitAllWorkDone()` waits
for them too. Do not call `WaitAllWorkDone()` from inside a task, it would wait for itself.

### Test ###

Unit tests use [googletest](https://github.com/google/googletest), which is downloaded by CMake.
They are not built by default. CMake 3.16 or later is required.

```
cmake -S . -B build -DKOTHREADPOOL_BUILD_TESTS=ON
cmake --build build --config Release
cd build
ctest -C Release --output-on-failure
```

### Migration from previous versions ###

This version is **not compatible** with previous versions. `SetWaitingCnt()` and the public
members `waiting_cnt_` and `done_cnt_` have been removed. `WaitAllWorkDone()` no longer needs
a task count.

1. Delete every `SetWaitingCnt(n)` call.

    ```cpp
    // before
    tpool.SetWaitingCnt(3);
    tpool.AssignTask(func1);
    tpool.AssignTask(func2);
    tpool.AssignTask(func3);
    tpool.WaitAllWorkDone();

    // after
    tpool.AssignTask(func1);
    tpool.AssignTask(func2);
    tpool.AssignTask(func3);
    tpool.WaitAllWorkDone();
    ```

2. If another thread assigns tasks, call `join()` on that thread before `WaitAllWorkDone()`
   (see the note above). Previously the count made `WaitAllWorkDone()` wait for tasks that
   were not assigned yet. **This case compiles without any error, so check it yourself.**

3. If you set a count smaller than the number of assigned tasks to return early, note that
   `WaitAllWorkDone()` now waits for all of them.

4. If you read `done_cnt_` or `waiting_cnt_` directly, count in your own tasks instead,
   for example with a `std::atomic<int>`.

5. The unused `CondVar` class and `ENUM_COND_VAR_RSLT` have been removed. If you used them
   directly, use `std::condition_variable` instead.

6. `Terminate()` has been split into two functions.
    - `Terminate()`, `Terminate(false)` -> `TerminateGracefully()`
    - `Terminate(true)` -> `TerminateImmediately()`

7. C++17 or later is required. Previous versions supported C++11.

8. CMake 3.10 or later is required to build the sample.
