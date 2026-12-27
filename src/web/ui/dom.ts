/* Copy text to the clipboard. Tries execCommand first, falls back to the Clipboard API. */
export function copyText(text: string): void {
  const ta = document.createElement('textarea');
  ta.value = text;
  ta.style.position = 'fixed';
  ta.style.left = '-9999px';
  document.body.appendChild(ta);
  ta.select();

  let ok = false;
  try {
    ok = document.execCommand('copy');
  } catch { /* ignore */ }

  // Always remove the temp textarea to avoid focus issues
  document.body.removeChild(ta);

  if (ok) return;

  if (navigator.clipboard && window.isSecureContext) {
    navigator.clipboard.writeText(text).catch(() => {
      alert('copy failed, please copy manually.');
    });
    return;
  }

  alert('copy failed, please copy manually.');
}

/* Open a file selection dialog and read the contents of the text file selected by the user. */
export function pickTextFile(): Promise<string> {
  return new Promise((resolve) => {
    const input = document.createElement('input');
    input.type = 'file';
    input.onchange = () => {
      const file = input.files![0];
      const reader = new FileReader();
      reader.onload = () => resolve(reader.result as string);
      reader.onerror = () => resolve("");
      reader.readAsText(file, 'UTF-8');
    };
    // Cancelling the dialog fires no onchange, so use focus as a fallback
    const onFocus = () => {
      setTimeout(() => {
        if (!input.files?.length) resolve("");
      }, 300);
      window.removeEventListener('focus', onFocus);
    };
    window.addEventListener('focus', onFocus);
    input.click();
  });
}

/* Trigger the browser to download a text file. */
export function downloadText(text: string, filename: string = 'data.txt'): void {
  const blob = new Blob([text], { type: 'text/plain;charset=utf-8' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 100);
}
