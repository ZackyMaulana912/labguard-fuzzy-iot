// Logo LabGuard, sama dengan logo di stiker alat (rakit/buat_stiker.py)
export function Logo({ ukuran = 38 }: { ukuran?: number }) {
  return (
    <svg width={ukuran} height={ukuran} viewBox="0 0 100 100" aria-hidden="true">
      <path d="M50 3C63 11 78 14 92 14V44C92 70 74 87 50 97C26 87 8 70 8 44V14C22 14 37 11 50 3Z"
            fill="#fff" stroke="#111" strokeWidth="7.5" strokeLinejoin="round" />
      <path d="M50 11C61 18 73 21 84 21V44C84 65 70 79 50 88C30 79 16 65 16 44V21C27 21 39 18 50 11Z"
            fill="none" stroke="#111" strokeWidth="2.2" opacity="0.5" />
      <path d="M37 27C45 39 51 47 51 57C51 65.5 44.7 72 37 72C29.3 72 23 65.5 23 57C23 47 29 39 37 27Z" fill="#3a8fd9" />
      <path d="M29.5 56C29.5 51 31.5 47 34 43.5" fill="none" stroke="#fff" strokeWidth="3" strokeLinecap="round" />
      <rect x="61" y="22" width="10" height="38" rx="5" fill="none" stroke="#111" strokeWidth="3.5" />
      <circle cx="66" cy="64" r="8.5" fill="#111" />
      <circle cx="66" cy="64" r="6.3" fill="#c62828" />
      <rect x="64" y="36" width="4" height="26" fill="#c62828" />
      <path d="M73 29h4M73 37h4M73 45h4M73 53h4" stroke="#111" strokeWidth="2.5" strokeLinecap="round" />
    </svg>
  );
}
