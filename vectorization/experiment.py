import numpy as np
import time
import copy

# Try to import cupy for GPU acceleration
try:
    import cupy as cp
    HAS_GPU = True
except ImportError:
    HAS_GPU = False
    print("CuPy not found. GPU test will be skipped.")

def measure_speedup():
    size = 6400000
    iterations = 5 # Fewer iterations for pure Python due to slowness

    # --- 1. Pure Python List ---
    a = list(range(size))
    b = list(range(size))
    
    start = time.perf_counter()
    # Note: We only do 1 iteration here because Python loops are extremely slow
    for i in range(size):
        a[i] += b[i]
    end = time.perf_counter()
    python_time = end - start
    print(f"Python List Time: {python_time:.6f} s")

    # --- 2. NumPy (CPU Vectorization) ---
    na = np.random.randint(1, 1000, size)
    nb = np.random.randint(1, 1000, size)
    
    # Warm up
    _ = na + nb
    
    start = time.perf_counter()
    for _ in range(iterations):
        na += nb
    end = time.perf_counter()
    numpy_time = (end - start) / iterations
    print(f"NumPy Time:       {numpy_time:.6f} s")

    # --- 3. CuPy (GPU Acceleration) ---
    if HAS_GPU:
        # Move data to GPU memory
        ga = cp.array(na)
        gb = cp.array(nb)
        
        # Warm up and synchronization
        _ = ga + gb
        cp.cuda.Stream.null.synchronize()
        
        start = time.perf_counter()
        for _ in range(iterations):
            ga += gb
        # Important: GPU operations are asynchronous; must synchronize to time correctly
        cp.cuda.Stream.null.synchronize()
        end = time.perf_counter()
        
        cupy_time = (end - start) / iterations
        print(f"CuPy (GPU) Time:  {cupy_time:.6f} s")
    
    # --- Results ---
    print("-" * 30)
    print(f"NumPy Speedup vs Python: {python_time / numpy_time:.2f}x")
    if HAS_GPU:
        print(f"CuPy Speedup vs NumPy:   {numpy_time / cupy_time:.2f}x")
        print(f"Total GPU Speedup:       {python_time / cupy_time:.2f}x")

if __name__ == "__main__":
    measure_speedup()