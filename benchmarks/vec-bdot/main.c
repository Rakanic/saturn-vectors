#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rvv_mx.h"
#include "bme.h"

extern const size_t M;
extern const size_t N;
extern const size_t K;
extern uint8_t a_src[] __attribute__((aligned(64)));
extern uint8_t b_src[] __attribute__((aligned(64)));
extern uint32_t r[] __attribute__((aligned(64)));
extern uint32_t rt[] __attribute__((aligned(64)));

#define TCM_BASE 0x70000000
#define TCM_BASE_RES (0x70000000 + M * K)
// #define TCM_BASE_RES 0x70000000

uint8_t *a;
uint8_t *b;
uint32_t *r_dst;

void matmul_opu() {
    int cycles_start;
    int cycles_end;
    uint32_t res[N * N];
    memset(res, 0, N * N * sizeof(uint32_t));
    int vl;
    asm volatile("csrr %0, cycle" : "=r"(cycles_start));

    VSETVLI_ALTFMT(vl, N, SEW_E8, LMUL_M1, 0);
    for (int i = 0; i < N; i += vl) {
        for (int j = 0; j < N; j += vl) {
            VSETVLI_ALTFMT_X0(vl, SEW_E32, LMUL_M4, 0);
            asm volatile("vmv.v.i v0, 0");
            OPMVINBCAST("x1", "x0");
            VSETVLI_ALTFMT_X0(vl, SEW_E8, LMUL_M1, 1);
            for (int k = 0; k < N; k ++) {
                asm volatile("vle8.v v0, (%0)" :: "r"(a + i + k * N));
                asm volatile("vle8.v v1, (%0)" :: "r"(b + j + k * N));
                OPFMACC("x1", "x1", "x0");
            }
            VSETVLI_ALTFMT_X0(vl, SEW_E32, LMUL_M4, 0);
            for (int l = 0; l < vl; l ++) {
                OPMVOUT("x0", "x1", l);
                asm volatile("vle32.v v4, (%0)" :: "r"(res + (i + l) * N + j));
                asm volatile("vadd.vv v0, v0, v4");
                asm volatile("vle32.v v0, (%0)" :: "r"(res + (i + l) * N + j));
            }
        }
    }

    asm volatile("fence");
    asm volatile("csrr %0, cycle" : "=r"(cycles_end));
    printf("Cycles (OPU): %d\n", cycles_end - cycles_start);
    // for (int i = 0; i < N * N; i ++) {
    //     if (res[i] != rt[i]) {
    //         printf("Bad value at index %d: got %d, expected %d\n", i, res[i], r[i]);
    //         exit(1);
    //     }
    // }
}

void matmul_bdot_i(int check) {
    int cycles_start;
    int cycles_end;
#ifdef TCM_BASE_RES
    uint32_t *res = (uint32_t *) TCM_BASE_RES;
#else
    uint32_t res[M * N];
#endif
    memset(res, 0, M * N * sizeof(uint32_t));
    int vl;
    asm volatile("csrr %0, cycle" : "=r"(cycles_start));

    VSETVLI_ALTFMT(vl, K, SEW_E8, LMUL_M1, 0);

    for (int j = 0; j < N; j += 16) {
        for (int k = 0; k < K; k += vl) {
            // Load B
            uint8_t *b_base = b + j * K + k;
            asm volatile("vle8.v v16, (%0)" :: "r"(b_base));
            b_base += K;
            asm volatile("vle8.v v17, (%0)" :: "r"(b_base));
            b_base += K;
            asm volatile("vle8.v v18, (%0)" :: "r"(b_base));
            b_base += K;
            asm volatile("vle8.v v19, (%0)" :: "r"(b_base));
            b_base += K;
            asm volatile("vle8.v v20, (%0)" :: "r"(b_base));
            b_base += K;
            asm volatile("vle8.v v21, (%0)" :: "r"(b_base));
            b_base += K;
            asm volatile("vle8.v v22, (%0)" :: "r"(b_base));
            b_base += K;
            asm volatile("vle8.v v23, (%0)" :: "r"(b_base));
            b_base += K;

            uint8_t *b_base_2 = b + (j + 8) * K + k;
            asm volatile("vle8.v v24, (%0)" :: "r"(b_base_2));
            b_base_2 += K;
            asm volatile("vle8.v v25, (%0)" :: "r"(b_base_2));
            b_base_2 += K;
            asm volatile("vle8.v v26, (%0)" :: "r"(b_base_2));
            b_base_2 += K;
            asm volatile("vle8.v v27, (%0)" :: "r"(b_base_2));
            b_base_2 += K;
            asm volatile("vle8.v v28, (%0)" :: "r"(b_base_2));
            b_base_2 += K;
            asm volatile("vle8.v v29, (%0)" :: "r"(b_base_2));
            b_base_2 += K;
            asm volatile("vle8.v v30, (%0)" :: "r"(b_base_2));
            b_base_2 += K;
            asm volatile("vle8.v v31, (%0)" :: "r"(b_base_2));

            uint8_t *a_base = a + k;
            uint32_t *res_base = res + j;
            uint8_t *a_base_next = a_base + K;
            uint32_t *res_base_next = res_base + N;
            asm volatile("vle8.v v8, (%0)" :: "r"(a_base));
            asm volatile("vle8.v v12, (%0)" :: "r"(res_base));
            for (int i = 0; i < M - 4; i += 4) {
                asm volatile("vle8.v v9, (%0)" :: "r"(a_base_next));
                VQBDOTUA_VV(V12, V16, V8);
                a_base_next += K;
                asm volatile("vle8.v v13, (%0)" :: "r"(res_base_next));
                res_base_next += N;
                VQBDOTUA_VV(V12, V25, V8);
                asm volatile("vse8.v v12, (%0)" :: "r"(res_base));
                res_base += N;

                asm volatile("vle8.v v10, (%0)" :: "r"(a_base_next));
                VQBDOTUA_VV(V13, V16, V9);
                a_base_next += K;
                asm volatile("vle8.v v14, (%0)" :: "r"(res_base_next));
                res_base_next += N;
                VQBDOTUA_VV(V13, V25, V9);
                asm volatile("vse8.v v13, (%0)" :: "r"(res_base));
                res_base += N;

                asm volatile("vle8.v v11, (%0)" :: "r"(a_base_next));
                VQBDOTUA_VV(V14, V16, V10);
                a_base_next += K;
                asm volatile("vle8.v v15, (%0)" :: "r"(res_base_next));
                res_base_next += N;
                VQBDOTUA_VV(V14, V25, V10);
                asm volatile("vse8.v v14, (%0)" :: "r"(res_base));
                res_base += N;

                asm volatile("vle8.v v8, (%0)" :: "r"(a_base_next));
                VQBDOTUA_VV(V15, V16, V11);
                a_base_next += K;
                asm volatile("vle8.v v12, (%0)" :: "r"(res_base_next));
                res_base_next += N;
                VQBDOTUA_VV(V15, V25, V11);
                asm volatile("vse8.v v15, (%0)" :: "r"(res_base));
                res_base += N;
            }
            asm volatile("vle8.v v9, (%0)" :: "r"(a_base_next));
            VQBDOTUA_VV(V12, V16, V8);
            asm volatile("vle8.v v13, (%0)" :: "r"(res_base_next));
            VQBDOTUA_VV(V12, V25, V8);
            asm volatile("vse8.v v12, (%0)" :: "r"(res_base));
            a_base_next += K;
            res_base += N;
            res_base_next += N;

            asm volatile("vle8.v v10, (%0)" :: "r"(a_base_next));
            VQBDOTUA_VV(V13, V16, V9);
            asm volatile("vle8.v v14, (%0)" :: "r"(res_base_next));
            VQBDOTUA_VV(V13, V25, V9);
            asm volatile("vse8.v v13, (%0)" :: "r"(res_base));
            a_base_next += K;
            res_base += N;
            res_base_next += N;

            asm volatile("vle8.v v11, (%0)" :: "r"(a_base_next));
            VQBDOTUA_VV(V14, V16, V10);
            asm volatile("vle8.v v15, (%0)" :: "r"(res_base_next));
            VQBDOTUA_VV(V14, V25, V10);
            asm volatile("vse8.v v14, (%0)" :: "r"(res_base));
            a_base_next += K;
            res_base += N;
            res_base_next += N;

            VQBDOTUA_VV(v15, V16, V11);
            VQBDOTUA_VV(V15, V25, V11);
            asm volatile("vse8.v v15, (%0)" :: "r"(res_base));
        }
    }

    asm volatile("fence");
    asm volatile("csrr %0, cycle" : "=r"(cycles_end));
    int cycles = cycles_end - cycles_start;
    printf("Cycles: %d\n", cycles);
    float optimal_cycles = M * N * K / 128.0;
    int utilization = (int) (optimal_cycles / cycles * 100000);
    printf("Utilization: %d.%d%%\n", utilization / 1000, utilization % 1000);
    if (check) {
        for (int i = 0; i < M * N; i ++) {
            if (res[i] != r[i]) {
                printf("Bad value at index %d: got %d, expected %d\n", i, res[i], r[i]);
                exit(1);
            }
        }
        printf("Test passed\n");
    }
}

void matmul_bdot_simple(int check) {
    int cycles_start;
    int cycles_end;
    uint32_t res[M * N];
    memset(res, 0, M * N * sizeof(uint32_t));
    int vl;
    asm volatile("csrr %0, cycle" : "=r"(cycles_start));

    VSETVLI_ALTFMT(vl, K, SEW_E8, LMUL_M1, 0);

    for (int i = 0; i < M; i += 13) {
        for (int j = 0; j < N; j += 16) {
            // Zero output registers
            asm volatile("vmv.v.i v16, 0");
            asm volatile("vmv.v.i v17, 0");
            asm volatile("vmv.v.i v18, 0");
            asm volatile("vmv.v.i v19, 0");
            asm volatile("vmv.v.i v20, 0");
            asm volatile("vmv.v.i v21, 0");
            asm volatile("vmv.v.i v22, 0");
            asm volatile("vmv.v.i v23, 0");
            asm volatile("vmv.v.i v24, 0");
            asm volatile("vmv.v.i v25, 0");
            asm volatile("vmv.v.i v26, 0");
            asm volatile("vmv.v.i v27, 0");
            asm volatile("vmv.v.i v28, 0");

            for (int k = 0; k < K; k += vl) {
                // Load B
                uint8_t *b_base = b + j * K + k;
                asm volatile("vle8.v v0, (%0)" :: "r"(b_base));
                b_base += K;
                asm volatile("vle8.v v1, (%0)" :: "r"(b_base));
                b_base += K;
                asm volatile("vle8.v v2, (%0)" :: "r"(b_base));
                b_base += K;
                asm volatile("vle8.v v3, (%0)" :: "r"(b_base));
                b_base += K;
                asm volatile("vle8.v v4, (%0)" :: "r"(b_base));
                b_base += K;
                asm volatile("vle8.v v5, (%0)" :: "r"(b_base));
                b_base += K;
                asm volatile("vle8.v v6, (%0)" :: "r"(b_base));
                b_base += K;
                asm volatile("vle8.v v7, (%0)" :: "r"(b_base));
                b_base += K;

                uint8_t *b_base_2 = b + (j + 8) * K + k;
                asm volatile("vle8.v v8, (%0)" :: "r"(b_base_2));
                b_base_2 += K;
                asm volatile("vle8.v v9, (%0)" :: "r"(b_base_2));
                b_base_2 += K;
                asm volatile("vle8.v v10, (%0)" :: "r"(b_base_2));
                b_base_2 += K;
                asm volatile("vle8.v v11, (%0)" :: "r"(b_base_2));
                b_base_2 += K;
                asm volatile("vle8.v v12, (%0)" :: "r"(b_base_2));
                b_base_2 += K;
                asm volatile("vle8.v v13, (%0)" :: "r"(b_base_2));
                b_base_2 += K;
                asm volatile("vle8.v v14, (%0)" :: "r"(b_base_2));
                b_base_2 += K;
                asm volatile("vle8.v v15, (%0)" :: "r"(b_base_2));

                // Load A
                uint8_t *a_base = a + i * K + k;
                uint8_t *a_current;
                
                #define NEXT_A_TAIL(acc, b_group, a_reg) \
                    VQBDOTUA_VV(acc, b_group, a_reg);
                
                #define NEXT_A(acc, b_group, a_reg, next_a_reg) \
                    a_current += K; \
                    asm volatile("vle8.v " next_a_reg ", (%0)" :: "r"(a_current)); \
                    NEXT_A_TAIL(acc, b_group, a_reg)
                
                // Multiply
                a_current = a_base;
                asm volatile("vle8.v v30, (%0)" :: "r"(a_base));
                NEXT_A(V16, V0, V30, "v31")
                NEXT_A(V17, V0, V31, "v29")
                NEXT_A(V18, V0, V29, "v30")
                NEXT_A(V19, V0, V30, "v31")
                NEXT_A(V20, V0, V31, "v29")
                NEXT_A(V21, V0, V29, "v30")
                NEXT_A(V22, V0, V30, "v31")
                NEXT_A(V23, V0, V31, "v29")
                NEXT_A(V24, V0, V29, "v30")
                NEXT_A(V25, V0, V30, "v31")
                NEXT_A(V26, V0, V31, "v29")
                NEXT_A(V27, V0, V29, "v30")
                NEXT_A_TAIL(V28, V0, V30)

                a_current = a_base;
                asm volatile("vle8.v v30, (%0)" :: "r"(a_base));
                NEXT_A(V16, V9, V30, "v31")
                NEXT_A(V17, V9, V31, "v29")
                NEXT_A(V18, V9, V29, "v30")
                NEXT_A(V19, V9, V30, "v31")
                NEXT_A(V20, V9, V31, "v29")
                NEXT_A(V21, V9, V29, "v30")
                NEXT_A(V22, V9, V30, "v31")
                NEXT_A(V23, V9, V31, "v29")
                NEXT_A(V24, V9, V29, "v30")
                NEXT_A(V25, V9, V30, "v31")
                NEXT_A(V26, V9, V31, "v29")
                NEXT_A(V27, V9, V29, "v30")
                NEXT_A_TAIL(V28, V9, V30)
            }
            VSETVLI_ALTFMT_X0(16, SEW_E32, LMUL_M1, 0);
            uint32_t *res_base = res + i * N + j;
            asm volatile("vse32.v v16, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v17, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v18, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v19, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v20, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v21, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v22, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v23, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v24, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v25, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v26, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v27, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v28, (%0)" :: "r"(res_base));
            VSETVLI_ALTFMT_X0(K, SEW_E8, LMUL_M1, 0);
        }
    }

    asm volatile("fence");
    asm volatile("csrr %0, cycle" : "=r"(cycles_end));
    int cycles = cycles_end - cycles_start;
    printf("Cycles: %d\n", cycles);
    float optimal_cycles = M * N * K / 128.0;
    int utilization = (int) (optimal_cycles / cycles * 100000);
    printf("Utilization: %d.%d%%\n", utilization / 1000, utilization % 1000);
    if (check) {
        for (int i = 0; i < M * N; i ++) {
            if (res[i] != r[i]) {
                printf("Bad value at index %d: got %d, expected %d\n", i, res[i], r[i]);
                exit(1);
            }
        }
        printf("Test passed\n");
    }
}

/*
void matmul_bdot_multi_acc_unroll_m_32_rescheduled_old(int check) {
    int cycles_start;
    int cycles_end;
    uint32_t res[M * N];
    memset(res, 0, M * N * sizeof(uint32_t));
    int vl;
    asm volatile("csrr %0, cycle" : "=r"(cycles_start));

    VSETVLI_ALTFMT(vl, K, SEW_E8, LMUL_M1, 0);

    // Load first B0
    uint8_t *b0_base_first = b;
    asm volatile("vle8.v v16, (%0)" :: "r"(b0_base_first));
    b0_base_first += K;
    asm volatile("vle8.v v17, (%0)" :: "r"(b0_base_first));
    b0_base_first += K;
    asm volatile("vle8.v v18, (%0)" :: "r"(b0_base_first));
    b0_base_first += K;
    asm volatile("vle8.v v19, (%0)" :: "r"(b0_base_first));
    b0_base_first += K;
    asm volatile("vle8.v v20, (%0)" :: "r"(b0_base_first));
    b0_base_first += K;
    asm volatile("vle8.v v21, (%0)" :: "r"(b0_base_first));
    b0_base_first += K;
    asm volatile("vle8.v v22, (%0)" :: "r"(b0_base_first));
    b0_base_first += K;
    asm volatile("vle8.v v23, (%0)" :: "r"(b0_base_first));

    // Load first A0
    uint8_t *a0_base_first = a;
    asm volatile("vle8.v v0, (%0)" :: "r"(a0_base_first));
    a0_base_first += K;
    asm volatile("vle8.v v1, (%0)" :: "r"(a0_base_first));
    a0_base_first += K;
    asm volatile("vle8.v v2, (%0)" :: "r"(a0_base_first));
    a0_base_first += K;
    asm volatile("vle8.v v3, (%0)" :: "r"(a0_base_first));
    a0_base_first += K;
    asm volatile("vle8.v v4, (%0)" :: "r"(a0_base_first));
    a0_base_first += K;
    asm volatile("vle8.v v5, (%0)" :: "r"(a0_base_first));
    a0_base_first += K;
    asm volatile("vle8.v v6, (%0)" :: "r"(a0_base_first));
    a0_base_first += K;
    asm volatile("vle8.v v7, (%0)" :: "r"(a0_base_first));

    for (int j = 0; j < N; j += 16) {
        int j_K = j * K;
        int j_K2 = j_K + 8 * K;
        for (int i = 0; i < M; i += 16) {
            int i_K = i * K;
            uint32_t *res_base = res + i * N + j;
            uint32_t *res_base2 = res_base + 8;
            VDOTSETZEROBC_VV();
            int k;

            for (k = 0; k < K - vl; k += vl) {
                uint8_t *a0_base_next = a + k + vl + i_K; // Next iteration
                uint8_t *a1_base = a + k + i_K + 8 * K; // Current iteration
                uint8_t *b0_base_next = b + k + vl + j_K; // Next iteration
                uint8_t *b1_base = b + k + j_K2; // Current iteration

                VQBDOTUA_VV(X0, V19, V0); // A0 = V0, B0 = V16

                // Load B1 (current)
                asm volatile("vle8.v v24, (%0)" :: "r"(b1_base));
                b1_base += K;
                asm volatile("vle8.v v25, (%0)" :: "r"(b1_base));
                b1_base += K;
                asm volatile("vle8.v v26, (%0)" :: "r"(b1_base));
                b1_base += K;
                asm volatile("vle8.v v27, (%0)" :: "r"(b1_base));
                b1_base += K;
                asm volatile("vle8.v v28, (%0)" :: "r"(b1_base));
                b1_base += K;
                asm volatile("vle8.v v29, (%0)" :: "r"(b1_base));
                b1_base += K;
                asm volatile("vle8.v v30, (%0)" :: "r"(b1_base));
                b1_base += K;
                asm volatile("vle8.v v31, (%0)" :: "r"(b1_base));

                VQBDOTUA_VV(X16, V27, V0); // A0 = V0, B1 = V24

                // Load A1 (current)
                asm volatile("vle8.v v8, (%0)" :: "r"(a1_base));
                a1_base += K;
                asm volatile("vle8.v v9, (%0)" :: "r"(a1_base));
                a1_base += K;
                asm volatile("vle8.v v10, (%0)" :: "r"(a1_base));
                a1_base += K;
                asm volatile("vle8.v v11, (%0)" :: "r"(a1_base));
                a1_base += K;
                asm volatile("vle8.v v12, (%0)" :: "r"(a1_base));
                a1_base += K;
                asm volatile("vle8.v v13, (%0)" :: "r"(a1_base));
                a1_base += K;
                asm volatile("vle8.v v14, (%0)" :: "r"(a1_base));
                a1_base += K;
                asm volatile("vle8.v v15, (%0)" :: "r"(a1_base));

                VQBDOTUA_VV(X8, V19, V8); // A1 = V8, B0 = V16

                // Load A0 (next)
                asm volatile("vle8.v v0, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v1, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v2, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v3, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v4, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v5, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v6, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v7, (%0)" :: "r"(a0_base_next));

                VQBDOTUA_VV(X24, V27, V8); // A1 = V8, B1 = V24

                // Load B0 (next)
                asm volatile("vle8.v v16, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v17, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v18, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v19, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v20, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v21, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v22, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v23, (%0)" :: "r"(b0_base_next));
            }
            
            uint8_t *a0_base_next = a + i_K + K * 16; // Next iteration
            uint8_t *a1_base = a + k + i_K + 8 * K; // Current iteration
            uint8_t *b0_base_next = b + j_K; // Next iteration
            uint8_t *b1_base = b + k + j_K2; // Current iteration
            int final = j == N - 16 && i == M - 16;
            if (i == M - 16) {
                b0_base_next += K * 16;
                a0_base_next = a;
            }

            VQBDOTUA_VV(X0, V19, V0); // A0 = V0, B0 = V16

            // Load B1 (current)
            asm volatile("vle8.v v24, (%0)" :: "r"(b1_base));
            b1_base += K;
            asm volatile("vle8.v v25, (%0)" :: "r"(b1_base));
            b1_base += K;
            asm volatile("vle8.v v26, (%0)" :: "r"(b1_base));
            b1_base += K;
            asm volatile("vle8.v v27, (%0)" :: "r"(b1_base));
            b1_base += K;
            asm volatile("vle8.v v28, (%0)" :: "r"(b1_base));
            b1_base += K;
            asm volatile("vle8.v v29, (%0)" :: "r"(b1_base));
            b1_base += K;
            asm volatile("vle8.v v30, (%0)" :: "r"(b1_base));
            b1_base += K;
            asm volatile("vle8.v v31, (%0)" :: "r"(b1_base));

            VQBDOTUA_VV(X16, V27, V0); // A0 = V0, B1 = V24

            // Load A1 (current)
            asm volatile("vle8.v v8, (%0)" :: "r"(a1_base));
            a1_base += K;
            asm volatile("vle8.v v9, (%0)" :: "r"(a1_base));
            a1_base += K;
            asm volatile("vle8.v v10, (%0)" :: "r"(a1_base));
            a1_base += K;
            asm volatile("vle8.v v11, (%0)" :: "r"(a1_base));
            a1_base += K;
            asm volatile("vle8.v v12, (%0)" :: "r"(a1_base));
            a1_base += K;
            asm volatile("vle8.v v13, (%0)" :: "r"(a1_base));
            a1_base += K;
            asm volatile("vle8.v v14, (%0)" :: "r"(a1_base));
            a1_base += K;
            asm volatile("vle8.v v15, (%0)" :: "r"(a1_base));

            // Writeback A0 * B0 (acc0, using A0 registers)
            VSETVLI_ALTFMT_X0(8, SEW_E32, LMUL_M1, 0);
            VDOTWB_VV(V0, X0, X3);
            asm volatile("vse32.v v0, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v1, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v2, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v3, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v4, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v5, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v6, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v7, (%0)" :: "r"(res_base));
            res_base += N;
            VSETVLI_ALTFMT_X0(vl, SEW_E8, LMUL_M1, 0);

            VQBDOTUA_VV(X8, V19, V8); // A1 = V8, B0 = V16

            // Load A0 (next)
            if (!final) {
                asm volatile("vle8.v v0, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v1, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v2, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v3, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v4, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v5, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v6, (%0)" :: "r"(a0_base_next));
                a0_base_next += K;
                asm volatile("vle8.v v7, (%0)" :: "r"(a0_base_next));
            }

            // Writeback A0 * B1 (acc16, using B0 registers)
            VSETVLI_ALTFMT_X0(8, SEW_E32, LMUL_M1, 0);
            VDOTWB_VV(V16, X16, X3);
            asm volatile("vse32.v v16, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v17, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v18, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v19, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v20, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v21, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v22, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v23, (%0)" :: "r"(res_base2));
            res_base2 += N;
            VSETVLI_ALTFMT_X0(vl, SEW_E8, LMUL_M1, 0);

            VQBDOTUA_VV(X24, V27, V8); // A1 = V8, B1 = V24

            // Load B0 (next)
            if (!final) {
                asm volatile("vle8.v v16, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v17, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v18, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v19, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v20, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v21, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v22, (%0)" :: "r"(b0_base_next));
                b0_base_next += K;
                asm volatile("vle8.v v23, (%0)" :: "r"(b0_base_next));
            }

            // Writeback A1 * B0 (acc8, using B1 registers)
            VSETVLI_ALTFMT_X0(8, SEW_E32, LMUL_M1, 0);
            VDOTWB_VV(V24, X8, X3);
            asm volatile("vse32.v v24, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v25, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v26, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v27, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v28, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v29, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v30, (%0)" :: "r"(res_base));
            res_base += N;
            asm volatile("vse32.v v31, (%0)" :: "r"(res_base));
            res_base += N;
            VSETVLI_ALTFMT_X0(vl, SEW_E8, LMUL_M1, 0);

            // Writeback A1 * B1 (acc24, using A1 registers)
            VSETVLI_ALTFMT_X0(8, SEW_E32, LMUL_M1, 0);
            VDOTWB_VV(V8, X24, X3);
            asm volatile("vse32.v v8, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v9, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v10, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v11, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v12, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v13, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v14, (%0)" :: "r"(res_base2));
            res_base2 += N;
            asm volatile("vse32.v v15, (%0)" :: "r"(res_base2));
            res_base2 += N;
            VSETVLI_ALTFMT_X0(vl, SEW_E8, LMUL_M1, 0);
        }
    }

    asm volatile("fence");
    asm volatile("csrr %0, cycle" : "=r"(cycles_end));
    printf("Cycles (BDot Multi-Acc) (Unroll M=32, rescheduled, old): %d\n", cycles_end - cycles_start);
    if (check) {
        for (int i = 0; i < M * N; i ++) {
            if (res[i] != r[i]) {
                printf("Bad value at index %d: got %d, expected %d\n", i, res[i], r[i]);
                exit(1);
            }
        }
        printf("Test passed\n");
    }
}
*/

int debug() {

    char buf[256];

    int vl;
    VSETVLI_ALTFMT(vl, 256, SEW_E8, LMUL_M1, 0);
    for (int i = 0; i < vl; i ++) {
        buf[i] = i;
    }
    asm volatile("vle8.v v0, (%0)" :: "r"(buf) : "memory");
    char out;
    for (int i = 0; i < vl; i ++) {
        asm volatile("vmv.x.s %0, v0" : "=r"(out));
        printf("%d\n", out);
        asm volatile("vslide1down.vx v0, v0, zero");
    }

    return 0;
}

int main() {

#ifdef TCM_BASE
    a = (uint8_t *) TCM_BASE;
    // b = a + M * K;
    
    memcpy(a, a_src, M * K);
    // memcpy(b, b_src, N * K);
#else
    a = a_src;
#endif
    b = b_src;

    matmul_bdot_i(0);
    matmul_bdot_i(1);

    exit(0);

    debug();

    return 0;
}