/* Leva1 deterministic parallelism: bit-level evidence harness.
 *
 * Compiled directly against the runtime + array pack (same TU shape
 * as generated code) so it can hash the raw f64 buffers. The Python
 * wrapper (tests/leve_parallel_integration.py) runs this binary
 * under NOD3_THREADS=1,2,3,4,8 x NOD3_SIMD=off,avx2,avx512 and
 * requires byte-identical stdout: that is the determinism contract
 * (output bits independent of thread count, scheduling and SIMD
 * level) stated in docs/leve-parallel.md.
 *
 * In-process reference checks (independent naive code, exact memcmp
 * / bit equality): matmul and elementwise versus the naive loops,
 * dot/sum/colsum versus the declared fixed-block reduction order
 * reimplemented here from the spec.
 */
#define NOD3_PACK_ARRAY 1
#include "nod3_general_runtime.h"

static int failures=0;
#define CHECK(cond,msg) do{ \
    if(!(cond)){printf("FAIL %s\n",msg);++failures;} \
}while(0)

static N3GValue map_get(N3GValue m,const char* key){
    for(size_t i=0;i<m.as.map->len;++i)
        if(!strcmp(m.as.map->keys[i],key))return m.as.map->values[i];
    return n3g_nil();
}
static int unwrap(N3GValue result,const char* what){
    N3GValue ok=map_get(result,"ok");
    if(ok.kind!=N3G_BOOLEAN||!ok.as.boolean){
        printf("FAIL %s: error=%s\n",what,
               map_get(result,"error").as.str);
        ++failures;
        return 0;
    }
    return (int)map_get(result,"value").as.number;
}
static const char* unwrap_err(N3GValue result){
    N3GValue ok=map_get(result,"ok");
    if(ok.kind==N3G_BOOLEAN&&ok.as.boolean)return NULL;
    return map_get(result,"error").as.str;
}
static uint64_t hash_handle(int handle){
    N3GArr* a=n3g_arr_slot(n3g_num((double)handle));
    size_t bytes=(size_t)a->rows*(size_t)a->cols*sizeof(double);
    const unsigned char* p=(const unsigned char*)a->data;
    uint64_t h=1469598103934665603ull;
    for(size_t i=0;i<bytes;++i){h^=p[i];h*=1099511628211ull;}
    return h;
}
static void print_hash(const char* name,int handle){
    N3GArr* a=n3g_arr_slot(n3g_num((double)handle));
    printf("%s %dx%d %016llx\n",name,a->rows,a->cols,
           (unsigned long long)hash_handle(handle));
}
static void close_h(int handle){
    n3g_try_arr_close(n3g_num((double)handle));
}
static int create_pattern(int rows,int cols){
    return unwrap(n3g_try_arr_create(n3g_num(rows),n3g_num(cols),
                                     n3g_str("pattern")),"pattern");
}
static int create_seq(int rows,int cols,const char* spec){
    return unwrap(n3g_try_arr_create(n3g_num(rows),n3g_num(cols),
                                     n3g_str(spec)),"seq");
}
static int op2(const char* op,int a,int b){
    return unwrap(n3g_try_arr_op(op,n3g_num(a),n3g_num(b),
                                 n3g_num(0)),op);
}
static int op1(const char* op,int a,double scalar){
    return unwrap(n3g_try_arr_op(op,n3g_num(a),n3g_nil(),
                                 n3g_num(scalar)),op);
}
static double stats(const char* op,int a){
    N3GValue r=n3g_try_arr_stats(op,n3g_num(a));
    N3GValue ok=map_get(r,"ok");
    if(ok.kind!=N3G_BOOLEAN||!ok.as.boolean){
        printf("FAIL stats %s\n",op);++failures;return 0;
    }
    return map_get(r,"value").as.number;
}
static void print_stats(const char* name,double v){
    uint64_t bits;memcpy(&bits,&v,8);
    printf("%s %.17g %016llx\n",name,v,(unsigned long long)bits);
}

/* Declared reduction order, reimplemented from docs/leve-parallel.md:
 * blocks of 16384, 8 lanes (tail <8 into lane 0), fixed lane tree,
 * block partials added in block order. */
static double ref_block_reduce(const double* a,const double* b,
                               size_t n,int mode){
    double total=0;
    for(size_t lo=0;lo<n;lo+=16384){
        size_t hi=lo+16384;if(hi>n)hi=n;
        double l[8]={0,0,0,0,0,0,0,0};
        size_t i=lo;
        for(;i+8<=hi;i+=8)
            for(int k=0;k<8;++k)
                l[k]+=mode==1?a[i+k]*b[i+k]:
                      mode==2?a[i+k]*a[i+k]:a[i+k];
        for(;i<hi;++i)
            l[0]+=mode==1?a[i]*b[i]:mode==2?a[i]*a[i]:a[i];
        total+=((l[0]+l[1])+(l[2]+l[3]))+((l[4]+l[5])+(l[6]+l[7]));
    }
    return total;
}
static int bits_equal(double x,double y){
    uint64_t a,b;memcpy(&a,&x,8);memcpy(&b,&y,8);return a==b;
}

int main(void){
    printf("threads=%d simd=%d\n",n3g_arr_threads(),
           n3g_arr_simd_level());

    /* --- reference checks, odd sizes, exact bits --- */
    {
        int a=create_pattern(37,53);
        int b=create_pattern(53,29);
        int c=op2("matmul",a,b);
        N3GArr* aa=n3g_arr_slot(n3g_num(a));
        N3GArr* bb=n3g_arr_slot(n3g_num(b));
        N3GArr* cc=n3g_arr_slot(n3g_num(c));
        int exact=1;
        for(int i=0;i<37&&exact;++i)
            for(int j=0;j<29;++j){
                double s=0;
                for(int k=0;k<53;++k)
                    s=fma(aa->data[i*53+k],bb->data[k*29+j],s); /* sistema: declared FMA semantics */
                if(!bits_equal(s,cc->data[i*29+j]))exact=0;
            }
        CHECK(exact,"matmul vs naive triple loop bit-exact");
        close_h(a);close_h(b);close_h(c);
    }
    {
        /* Reduction-order-sensitive data: large seq values. */
        int a=create_seq(1,2000003,"seq:1234567:891011:1000003");
        int b=create_pattern(2000003,1);
        N3GArr* aa=n3g_arr_slot(n3g_num(a));
        N3GArr* bb=n3g_arr_slot(n3g_num(b));
        double ref_dot=ref_block_reduce(aa->data,bb->data,2000003,1);
        double ref_sum=ref_block_reduce(aa->data,NULL,2000003,0);
        double naive=0;
        for(size_t i=0;i<2000003;++i)naive+=aa->data[i];
        printf("sum naive-sequential differs from declared order: "
               "%s\n",bits_equal(naive,ref_sum)?"no":"yes");
        int d=op2("dot",a,b);
        N3GArr* dd=n3g_arr_slot(n3g_num(d));
        CHECK(bits_equal(dd->data[0],ref_dot),
              "dot vs declared fixed-block order bit-exact");
        CHECK(bits_equal(stats("sum",a),ref_sum),
              "sum vs declared fixed-block order bit-exact");
        print_stats("dot_big",dd->data[0]);
        print_stats("sum_big",stats("sum",a));
        print_stats("mean_big",stats("mean",a));
        print_stats("std_big",stats("std",a));
        print_stats("norm_big",stats("norm",a));
        print_stats("min_big",stats("min",a));
        print_stats("max_big",stats("max",a));
        close_h(d);
        /* Fractional data: reduction order now changes last ulps,
         * so this check would catch any order drift. */
        int scaled=op1("scale",a,0.1);
        N3GArr* ss=n3g_arr_slot(n3g_num(scaled));
        double ref_scaled=ref_block_reduce(ss->data,NULL,2000003,0);
        double naive_scaled=0;
        for(size_t i=0;i<2000003;++i)naive_scaled+=ss->data[i];
        printf("scaled sum naive differs from declared order: %s\n",
               bits_equal(naive_scaled,ref_scaled)?"no":"yes");
        CHECK(bits_equal(stats("sum",scaled),ref_scaled),
              "scaled sum vs declared order bit-exact");
        print_stats("sum_scaled",stats("sum",scaled));
        close_h(scaled);
        close_h(a);close_h(b);
    }

    /* --- large ops above every parallel threshold, hashed --- */
    for(int rep=0;rep<3;++rep){
        int a=create_pattern(300,257);
        int b=create_pattern(257,129);
        int c=op2("matmul",a,b);
        if(rep==0)print_hash("matmul_300x257x129",c);
        else CHECK(hash_handle(c)!=0,"matmul repeat");
        close_h(a);close_h(b);close_h(c);
    }
    {
        int a=create_pattern(1000,1000);
        int b=create_seq(1000,1000,"seq:31:7:1009");
        const char* binops[]={"add","sub","mul"};
        for(int i=0;i<3;++i){
            int c=op2(binops[i],a,b);
            print_hash(binops[i],c);close_h(c);
        }
        int c=op1("scale",a,1.5);print_hash("scale",c);close_h(c);
        c=op1("shift",a,-0.25);print_hash("shift",c);close_h(c);
        c=op1("relu",b,0);print_hash("relu",c);close_h(c);
        c=op1("sigmoid",a,0);print_hash("sigmoid",c);close_h(c);
        c=op1("tanh",a,0);print_hash("tanh",c);close_h(c);
        c=op1("transpose",a,0);print_hash("transpose",c);close_h(c);
        int row=create_pattern(1,1000);
        c=op2("add_row",a,row);print_hash("add_row",c);close_h(c);
        close_h(row);
        int wide=create_pattern(1000,17);
        c=op2("hstack",a,wide);print_hash("hstack",c);close_h(c);
        close_h(wide);
        close_h(a);close_h(b);
    }
    {
        int a=create_seq(2000,1000,"seq:12345:678:99991");
        int c=op1("colsum",a,0);print_hash("colsum",c);
        /* colsum reference: block rows = 16384/1000 = 16 */
        N3GArr* aa=n3g_arr_slot(n3g_num(a));
        N3GArr* cc=n3g_arr_slot(n3g_num(c));
        int exact=1;
        for(int col=0;col<1000&&exact;++col){
            double total=0;
            for(int r0=0;r0<2000;r0+=16){
                double partial=0;
                int r1=r0+16<2000?r0+16:2000;
                for(int r=r0;r<r1;++r)
                    partial+=aa->data[(size_t)r*1000+col];
                total+=partial;
            }
            if(!bits_equal(total,cc->data[col]))exact=0;
        }
        CHECK(exact,"colsum vs declared block order bit-exact");
        close_h(c);
        c=op1("rowsum",a,0);print_hash("rowsum",c);close_h(c);
        close_h(a);
    }
    {
        int a=create_pattern(500,1000);
        int c=op1("softmax_rows",a,0);
        print_hash("softmax_rows",c);close_h(c);
        c=op1("normalize_rows",a,0);
        print_hash("normalize_rows",c);close_h(c);
        close_h(a);
        int z=create_seq(2000,100,"seq:77:3:10007");
        c=op1("zscore",z,0);print_hash("zscore",c);close_h(c);
        close_h(z);
    }
    {
        int p=create_pattern(2000,1000);
        print_hash("create_pattern",p);close_h(p);
        int s=create_seq(1,2000003,"seq:999983:17:1000003");
        print_hash("create_seq",s);close_h(s);
    }
    {
        /* join_lookup: 200k keys into a 50k dimension. */
        int keys=create_seq(200000,1,"seq:7919:13:50000");
        N3GValue flat=n3g_list();
        for(int i=0;i<50000;++i){
            n3g_push(flat,n3g_num(i));
            n3g_push(flat,n3g_num(i*0.5+1));
        }
        int dim=unwrap(n3g_try_arr_create(n3g_num(50000),
                                           n3g_num(2),flat),"dim");
        int c=op2("join_lookup",keys,dim);
        print_hash("join_lookup",c);close_h(c);
        close_h(keys);close_h(dim);
    }
    {
        /* Error paths stay defined under parallelism. */
        int a=create_pattern(1000,1000);
        const char* err=unwrap_err(n3g_try_arr_op(
            "scale",n3g_num(a),n3g_nil(),n3g_num(1e308)));
        /* pattern values <1, scale 1e308 stays finite; use mul of
         * two scaled copies for a real overflow. */
        int big=op1("scale",a,1e200);
        err=unwrap_err(n3g_try_arr_op("mul",n3g_num(big),
                                      n3g_num(big),n3g_num(0)));
        CHECK(err&&!strcmp(err,"non_finite_result"),
              "parallel mul overflow -> non_finite_result");
        err=unwrap_err(n3g_try_arr_op("add",n3g_num(999999),
                                      n3g_num(a),n3g_num(0)));
        CHECK(err&&!strcmp(err,"invalid_handle"),
              "forged handle -> invalid_handle");
        close_h(big);close_h(a);
    }
    printf(failures?"RESULT FAIL %d\n":"RESULT PASS\n",failures);
    return failures?1:0;
}
