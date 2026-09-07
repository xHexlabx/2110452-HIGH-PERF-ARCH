#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <immintrin.h>

// Helper to calculate time difference in seconds
double get_time_diff(struct timespec start, struct timespec end) {
    return (end.tv_sec - start.tv_sec) + (end.tv_nsec - start.tv_nsec) / 1e9;
}

// Scalar Version (Force no vectorization via compiler flags usually)
void add(int size, int *a, int *b) {
    for (int i = 0; i < size; i++) {
        a[i] += b[i];
    }
}

// AVX2 Vectorized Version
void add_avx(int size, int *a, int *b) {
    int i = 0;
    // Process 8 integers (256 bits) at a time
    for (; i <= size - 8; i += 8) {
        __m256i av = _mm256_loadu_si256((__m256i*)&a[i]);
        __m256i bv = _mm256_loadu_si256((__m256i*)&b[i]);
        av = _mm256_add_epi32(av, bv);
        _mm256_storeu_si256((__m256i*)&a[i], av);
    }
    // Clean up loop for remaining elements
    for (; i < size; i++) {
        a[i] += b[i];
    }
}

int main() {
    const int size = 1 << 24; // 16M elements
    const int iterations = 100;
    struct timespec start, end;

    // Memory alignment (32-byte for AVX)
    // In C11, aligned_alloc(alignment, size)
    size_t bytes = size * sizeof(int);
    int *a = (int*)aligned_alloc(32, bytes);
    int *b = (int*)aligned_alloc(32, bytes);

    if (a == NULL || b == NULL) {
        printf("Memory allocation failed\n");
        return 1;
    }

    // --- Experiment 1: Scalar ---
    for(int i=0; i<size; i++) { a[i] = i; b[i] = 1; } // Init
    
    clock_gettime(CLOCK_MONOTONIC, &start);
    for(int i=0; i<iterations; i++) {
        add(size, a, b);
    }
    clock_gettime(CLOCK_MONOTONIC, &end);
    double time_scalar = get_time_diff(start, end) / iterations;

    // --- Experiment 2: AVX2 ---
    for(int i=0; i<size; i++) { a[i] = i; b[i] = 1; } // Reset
    
    clock_gettime(CLOCK_MONOTONIC, &start);
    for(int i=0; i<iterations; i++) {
        add_avx(size, a, b);
    }
    clock_gettime(CLOCK_MONOTONIC, &end);
    double time_avx = get_time_diff(start, end) / iterations;

    // Results
    printf("Results for size: %d\n", size);
    printf("Scalar Avg Time: %f s\n", time_scalar);
    printf("AVX2 Avg Time:   %f s\n", time_avx);
    printf("Calculated Speedup: %.2fx\n", time_scalar / time_avx);

    free(a);
    free(b);
    return 0;
}