use std::collections::HashMap;
use std::hint::black_box;
use std::hash::{BuildHasher, Hasher};
use std::time::Instant;

// 1. Define the Hasher state
pub struct Fnv1aHasher {
    hash: u64,
}

impl Default for Fnv1aHasher {
    fn default() -> Self {
        Self {
            hash: 14_695_981_039_346_656_037, // FNV offset basis
        }
    }
}

// 2. Implement the Hasher trait
impl Hasher for Fnv1aHasher {
    // Process a block of bytes (equivalent to loop over key[i])
    fn write(&mut self, bytes: &[u8]) {
        for &byte in bytes {
            self.hash ^= byte as u64;
            self.hash = self.hash.wrapping_mul(1_099_511_628_211); // FNV prime (using wrapping arithmetic)
        }
    }

    // Apply the avalanche finalizer and return the result
    fn finish(&self) -> u64 {
        let mut hash = self.hash;

        hash ^= hash >> 30;
        hash = hash.wrapping_mul(0xbf58476d1ce4e5b9);
        hash ^= hash >> 27;
        hash = hash.wrapping_mul(0x94d049bb133111eb);
        hash ^= hash >> 31;

        hash
    }
}

// 3. Define the BuildHasher factory
#[derive(Default, Clone, Copy)]
pub struct BuildFnv1aHasher;

impl BuildHasher for BuildFnv1aHasher {
    type Hasher = Fnv1aHasher;

    fn build_hasher(&self) -> Self::Hasher {
        Fnv1aHasher::default()
    }
}

// 4. Create a clean type alias for readability
pub type Fnv1aHashMap<K, V> = HashMap<K, V, BuildFnv1aHasher>;

fn xorshift64(rng: &mut u64) -> u64 {
    let mut x = *rng;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *rng = x;
    x
}

fn shuffle_indices(arr: &mut [usize], rng: &mut u64) {
    if arr.len() < 2 {
        return;
    }
    for i in (1..arr.len()).rev() {
        let j = (xorshift64(rng) % (i as u64 + 1)) as usize;
        arr.swap(i, j);
    }
}

fn alloc_payloads(n: usize, tag: u64) -> Vec<Box<[u8]>> {
    (0..n)
        .map(|i| {
            let v = tag ^ (i as u64);
            Box::<[u8]>::from(v.to_le_bytes().as_slice())
        })
        .collect()
}

fn print_stat(label: &str, ops: usize, secs: f64) {
    let mops = (ops as f64 / secs) / 1e6;
    let ns_op = (secs * 1e9) / (ops as f64);
    println!(
        "  {:<26} {:7.2} ms | {:6.2} Mops/s | {:6.1} ns/op",
        label,
        secs * 1000.0,
        mops,
        ns_op
    );
}

fn run_suite(title: &str, n: usize, lookup_ops: usize, long_keys: bool) -> u64 {
    println!("\n=== {} (N = {}, Lookups = {}) ===", title, n, lookup_ops);

    let keys: Vec<String> = (0..n)
        .map(|i| {
            if long_keys {
                format!("long_prefix_key_{i:015}")
            } else {
                format!("k_{i:07}")
            }
        })
        .collect();

    let miss_keys: Vec<String> = (0..n)
        .map(|i| {
            if long_keys {
                format!("long_prefix_mis_{i:015}")
            } else {
                format!("m_{i:07}")
            }
        })
        .collect();

    let churn_keys: Vec<String> = (0..n)
        .map(|i| {
            if long_keys {
                format!("long_prefix_chn_{i:015}")
            } else {
                format!("c_{i:07}")
            }
        })
        .collect();

    let mut order: Vec<usize> = (0..n).collect();
    let mut rng = 0x123456789ABCDEF0u64;
    shuffle_indices(&mut order, &mut rng);

    let vals = alloc_payloads(n, 0xAAAA0000);
    let churn_vals = alloc_payloads(n, 0xBBBB0000);

    let mut map = HashMap::with_capacity_and_hasher(64, BuildFnv1aHasher);
    let mut checksum: u64 = 0;

    // 1. Insert
    let t0 = Instant::now();
    for (i, val) in vals.into_iter().enumerate() {
        map.insert(keys[i].clone(), val);
    }
    print_stat("Insert (unique)", n, t0.elapsed().as_secs_f64());

    // 2. Random Lookup (100% Hit)
    let t0 = Instant::now();
    for i in 0..lookup_ops {
        let idx = order[i % n];
        if let Some(v) = map.get(keys[idx].as_str()) {
            checksum = checksum.wrapping_add(v.len() as u64);
        }
    }
    print_stat("Random Lookup (100% Hit)", lookup_ops, t0.elapsed().as_secs_f64());

    // 3. Random Lookup (100% Miss)
    let t0 = Instant::now();
    for i in 0..lookup_ops {
        let idx = order[i % n];
        if map.get(miss_keys[idx].as_str()).is_some() {
            checksum = checksum.wrapping_add(1);
        }
    }
    print_stat("Random Lookup (100% Miss)", lookup_ops, t0.elapsed().as_secs_f64());

    // 4. Steady-state Churn
    let t0 = Instant::now();
    for (i, val) in churn_vals.into_iter().enumerate() {
        map.remove(keys[order[i]].as_str());
        map.insert(churn_keys[i].clone(), val);
    }
    print_stat("Churn (Remove+Insert)", n, t0.elapsed().as_secs_f64());

    // 5. Teardown
    let t0 = Instant::now();
    drop(map);
    print_stat("Free Map", n, t0.elapsed().as_secs_f64());

    black_box(checksum)
}

fn main() {
    let n = 500_000;
    let lookups = 2_000_000;

    let mut sink = 0u64;
    sink = sink.wrapping_add(run_suite("Short Keys (Rust String)", n, lookups, false));
    sink = sink.wrapping_add(run_suite("Long Keys (Rust String)", n, lookups, true));

    println!("\nChecksum: {sink}");
}
