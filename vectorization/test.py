import os
import random
import zipfile
import shutil

# ==========================================
# PART 1: The Solver Logic (เฉลยเพื่อทำ Output)
# ==========================================
MAX_N = 100
lengths = [0] * (MAX_N + 1)

def precompute_lengths():
    lengths[0] = 4  # "Ruff"
    lengths[1] = 5  # "Blitz"
    for i in range(2, MAX_N + 1):
        lengths[i] = lengths[i-2] + lengths[i-1]

def get_char(n, k):
    if n == 0: return "Ruff"[k]
    if n == 1: return "Blitz"[k]
    
    len_left = lengths[n-2]
    if k < len_left:
        return get_char(n-2, k)
    else:
        return get_char(n-1, k - len_left)

def solve_query(n, k):
    # ป้องกันกรณีสุ่มมาเกิน (แม้เราจะคุมไว้แล้ว)
    if k >= lengths[n]: return "Error"
    return get_char(n, k)

# เตรียมข้อมูลความยาว
precompute_lengths()

# ==========================================
# PART 2: Test Case Generator Configuration
# ==========================================

def generate_input_data(case_id):
    """
    ฟังก์ชันสำหรับกำหนดความยากง่ายของแต่ละเคส
    คืนค่าเป็น list ของ tuples [(n, k), (n, k), ...]
    """
    queries = []
    
    # Case 00: ตัวอย่างจากโจทย์ (Sanity Check)
    if case_id == 0:
        queries = [
            (0, 0), (0, 3), # Ruff
            (1, 0), (1, 4), # Blitz
            (2, 4), (2, 8), # RuffBlitz
            (3, 5)          # BlitzRuffBlitz
        ]
        
    # Case 01-02: Small Cases (N <= 10) เน้นเช็คความถูกต้องพื้นฐาน
    elif case_id <= 2:
        num_q = 10
        for _ in range(num_q):
            n = random.randint(0, 10)
            k = random.randint(0, lengths[n] - 1)
            queries.append((n, k))
            
    # Case 03-05: Medium Cases (N <= 40) เริ่มมีความยาวเยอะ
    elif case_id <= 5:
        num_q = 20
        for _ in range(num_q):
            n = random.randint(11, 40)
            k = random.randint(0, lengths[n] - 1)
            queries.append((n, k))
            
    # Case 06-08: Large Cases (N <= 90) เช็ค Overflow และ Time
    elif case_id <= 8:
        num_q = 50
        for _ in range(num_q):
            n = random.randint(50, 90)
            # สุ่ม K แบบกระจายๆ ทั้งต้น กลาง และท้าย
            k_choices = [
                random.randint(0, 1000), # ต้นๆ
                random.randint(0, lengths[n] - 1), # สุ่มมั่ว
                lengths[n] - 1 - random.randint(0, 1000) # ท้ายๆ
            ]
            k = random.choice(k_choices)
            # กันเหนียวเผื่อลบเพลินจนติดลบ
            k = max(0, min(k, lengths[n]-1))
            queries.append((n, k))
            
    # Case 09-10: Max Constraints & Edge Cases (N=100)
    else:
        num_q = 100
        for _ in range(num_q):
            n = random.randint(95, 100)
            # Edge cases: ตัวแรกสุด, ตัวท้ายสุด, ตัวที่จุดเชื่อมต่อ
            type_rand = random.random()
            if type_rand < 0.2:
                k = 0 # ตัวแรก
            elif type_rand < 0.4:
                k = lengths[n] - 1 # ตัวท้าย
            elif type_rand < 0.6:
                # ลองสุ่มแถวๆ รอยต่อ S(n-2) กับ S(n-1)
                mid_point = lengths[n-2]
                k = mid_point + random.randint(-5, 5)
                k = max(0, min(k, lengths[n]-1))
            else:
                k = random.randint(0, lengths[n] - 1)
            queries.append((n, k))

    return queries

# ==========================================
# PART 3: File Writer & Main Execution
# ==========================================

def write_test_cases():
    # 1. สร้างโฟลเดอร์
    folder_name = "ruffblitz_testcases"
    if os.path.exists(folder_name):
        shutil.rmtree(folder_name)
    os.makedirs(folder_name)
    
    print(f"Generating test cases in '{folder_name}'...")
    
    # กำหนดจำนวนไฟล์ Test Cases (เช่น 00 ถึง 10 รวม 11 ไฟล์)
    TOTAL_FILES = 11 
    
    for i in range(TOTAL_FILES):
        # Format ชื่อไฟล์ให้เป็น input00.txt, output00.txt
        file_id = f"{i:02d}"
        input_path = os.path.join(folder_name, f"input{file_id}.txt")
        output_path = os.path.join(folder_name, f"output{file_id}.txt")
        
        # Generate Data
        queries = generate_input_data(i)
        
        # Write Input File
        with open(input_path, 'w') as f_in:
            # บรรทัดแรก: จำนวน Query (Q)
            f_in.write(f"{len(queries)}\n")
            for n, k in queries:
                f_in.write(f"{n} {k}\n")
        
        # Write Output File (Calculated by Solver)
        with open(output_path, 'w') as f_out:
            for n, k in queries:
                ans = solve_query(n, k)
                f_out.write(f"{ans}\n")
                
        print(f"  - Generated Case {file_id}: {len(queries)} queries")

    # 2. Zip Folder (Optional: เพื่อความสะดวกในการ Upload)
    zip_filename = "ruffblitz_tests.zip"
    with zipfile.ZipFile(zip_filename, 'w', zipfile.ZIP_DEFLATED) as zipf:
        for root, dirs, files in os.walk(folder_name):
            for file in files:
                zipf.write(os.path.join(root, file), 
                           os.path.relpath(os.path.join(root, file), 
                           os.path.join(folder_name, '..')))
    
    print(f"\n✅ Success! Files are in folder '{folder_name}'")
    print(f"📦 Zipped file created: '{zip_filename}' (Ready for HackerRank upload)")

if __name__ == "__main__":
    write_test_cases()