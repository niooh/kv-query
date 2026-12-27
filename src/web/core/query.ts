import { getEntries, getIndex } from './data.ts';

/** Search over the index cache provided by the data module. */

// Set-based intersection; two pointers would avoid the Set allocation
function intersect(arrays: number[][]): number[] {
  if (!arrays.length) return [];
  return arrays.reduce((a, b) => {
    const setB = new Set(b);
    return a.filter(x => setB.has(x));
  });
}

function union(arrays: number[][]): number[] {
  return [...new Set(arrays.flat())];
}

export function search(terms: string[], strict: boolean, isAnd: boolean): { k: string; v: string }[] {
  const index = getIndex();
  const entries = getEntries();

  if (!index) return [];

  const { m: keywordMap, k: sortedKeywords } = index;

  const matchGroups = terms.map(term => {
    const ids = new Set<number>();
    if (strict) {
      if (keywordMap[term]) keywordMap[term].forEach(id => ids.add(id));
    } else {
      for (const kw of sortedKeywords) {
        if (kw.includes(term)) keywordMap[kw].forEach(id => ids.add(id));
      }
    }
    return [...ids];
  });

  const resultIds = isAnd ? intersect(matchGroups) : union(matchGroups);
  resultIds.sort((a, b) => a - b);
  return resultIds.map(id => entries[id]);
}
