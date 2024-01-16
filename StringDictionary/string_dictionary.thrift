enum TDictionaryDatumType {
  SMALLINT,
  INT,
  BIGINT,
  FLOAT,
  DECIMAL,
  DOUBLE,
  STR,
  TIME,
  TIMESTAMP,
  DATE,
  BOOL,
  INTERVAL_DAY_TIME,
  INTERVAL_YEAR_MONTH,
  POINT,
  LINESTRING,
  POLYGON,
  MULTIPOLYGON,
  TINYINT,
  GEOMETRY,
  GEOGRAPHY,
  MULTILINESTRING,
  MULTIPOINT
}

struct TDictionaryDatumSqlType {
  1: TDictionaryDatumType type;
  2: i64 dim;
  3: i64 scale;
}

/* union */ struct TDictionaryDatumVal {
  1: i64 int_val;
  2: double real_val;
  3: string str_val;
  4: list<TDictionaryDatum> arr_val;
}

struct TDictionaryDatum {
  1: TDictionaryDatumVal val;
  2: bool is_null;
}

enum TStringOpKind {
  LOWER,
  UPPER,
  INITCAP,
  SUBSTRING,
  REGEXP_REPLACE,
  REGEXP_SUBSTR,
  REGEXP_COUNT,
  SPLIT_PART,
  OVERLAY,
  REPLACE,
  TRIM,
  LTRIM,
  RTRIM,
  LPAD,
  RPAD,
  REVERSE,
  REPEAT,
  CONCAT,
  RCONCAT,
  JSON_VALUE,
  BASE64_ENCODE,
  BASE64_DECODE,
  URL_ENCODE,
  URL_DECODE,
  LLM_TRANSFORM,
  TRY_STRING_CAST,
  POSITION,
  JAROWINKLER_SIMILARITY,
  LEVENSHTEIN_DISTANCE,
  HASH,
  INVALID
}

struct TStringOpLiteralArg {
  1: i64 literal_idx
  2: TDictionaryDatumType literal_type
  3: TDictionaryDatum val
}

struct TStringOpInfo {
  1: TStringOpKind string_op_kind
  2: list<TStringOpLiteralArg> literal_args
  3: TDictionaryDatumSqlType return_type
}

struct TDictRef {
  1: i32 dbId,
  2: i32 dictId
}

exception TSDSException {
  1: string error_msg
}

struct TDictStatus {
  1: i64 start_time
  2: string host_name
  3: string version
}

struct TDictTranslationMap {
  1: i64 num_strings_not_translated
  2: list<i32> translated_ids
}

service RemoteStringDictionary {
  void create(1: TDictRef dict_ref, 2: bool is_temp) throws (1: TSDSException e)
  void drop(1: TDictRef dict_ref) throws (1: TSDSException e)
  i32 get(1: string str, 2: TDictRef dict_ref) throws (1: TSDSException e)
  string get_string(1: i32 string_id, 2: TDictRef dict_ref) throws (1: TSDSException e)
  i64 storage_entry_count(1: TDictRef dict_ref) throws (1: TSDSException e)
  list<i32> get_like_i32(1: string pattern, 2: bool icase, 3: bool is_simple, 4: string escape, 5: i64 generation, 6: TDictRef dict_ref) throws (1: TSDSException e)
  list<i64> get_like_i64(1: string pattern, 2: bool icase, 3: bool is_simple, 4: string escape, 5: i64 generation, 6: TDictRef dict_ref) throws (1: TSDSException e)
  list<i32> get_compare(1: string pattern, 4: string comp_operator, 5: i64 generation, 6: TDictRef dict_ref) throws (1: TSDSException e)
  list<i32> get_regexp_like(1: string pattern, 2: string escape, 3: i64 generation, 4: TDictRef dict_ref) throws (1: TSDSException e)
  list<i32> get_bulk(1: list<string> strings, 2: TDictRef dict_ref) throws (1: TSDSException e)
  list<i32> get_or_add_bulk(1: list<string> strings, 2: TDictRef dict_ref) throws (1: TSDSException e)
  list<list<i32>> get_or_add_bulk_array(1: list<list<string>> strings, 2: TDictRef dict_ref) throws (1: TSDSException e)
  TDictTranslationMap build_dictionary_translation_map(1: i64 src_generation, 2: i64 dest_generation, 3: TDictRef src_dict_ref, 4: TDictRef dest_dict_ref, 5: list<TStringOpInfo> string_op_infos) throws (1: TSDSException e)
  list<TDictionaryDatum> build_dictionary_numeric_translation_map(1: i64 src_generation, 2: TDictRef src_dict_ref, 3: list<TStringOpInfo> string_op_infos) throws (1: TSDSException e)
  list<i32> populate_string_ids(1: TDictRef dest_dict_ref, 2: list<i32> source_ids, 3: TDictRef source_dict_) throws (1: TSDSException e)
  list<list<i32>> populate_string_array_ids(1: TDictRef dest_dict_ref, 2: list<list<i32>> source_array_ids, 3: TDictRef source_dict_) throws (1: TSDSException e)
  list<i32> translate_string_ids(1: TDictRef dest_dict_ref, 2: list<i32> source_ids, 3: TDictRef source_dict_, 4: i32 dest_generation) throws (1: TSDSException e)
  bool checkpoint(1: TDictRef dict_id) throws (1: TSDSException e)
  TDictStatus get_status();
}
