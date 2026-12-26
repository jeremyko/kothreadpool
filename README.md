
# KoThreadPool #

### What ###

simple thread pool library for c++  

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
std::function<void()> temp_func1 = std::bind( &MyClass::MyThreadWork1, &myclass)  ;
tpool.AssignTask(temp_func1 )  ;
std::function<void()> temp_func2 = std::bind( &MyClass::MyThreadWork2, &myclass,1,1,1)  ;
tpool.AssignTask(temp_func2 )  ;
std::function<void()> temp_func3 = std::bind( &MyThreadWork )  ;
tpool.AssignTask(temp_func3 )  ;

//wait until all assigned works are done.
//or you can call "Terminate(true)" here to exit program. 
tpool.WaitAllWorkDone(); // --> blocking call. 

//At the end of the program, exit the thread pool.
tpool.Terminate(); //graceful terminate : wait until all work done
//tpool.Terminate(true); // terminate immediately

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

6. CMake 3.10 or later is required to build the sample.
