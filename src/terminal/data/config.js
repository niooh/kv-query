/*
 * Runtime configuration for kv_query, evaluated by the embedded QuickJS engine.
 * Modern JavaScript is supported (template literals, const, arrow functions, etc.).
 * You can edit this file and relaunch the CLI.
 */

/* Tag separator used inside each key. */
var separator = " | ";

/* Flat alternating list: [key1, value1, key2, value2, ...]. */
var KV_DATA = [
  "apple | fruit | red", "A sweet red fruit",
  "banana | fruit | yellow", "A long yellow fruit",
  "carrot | vegetable | orange", "A crunchy orange root",
  "tomato | fruit | red | vegetable", "Botanically a fruit, culinarily a vegetable",
  "grape | fruit | purple", "Small round fruit for wine"
];
