SELECT COUNT(*)
FROM tpcds_store_sales,
    tpcds_household_demographics,
    tpcds_time_dim,
    tpcds_store
WHERE  ss_sold_time_sk =  tpcds_time_dim.t_time_sk
    AND ss_hdemo_sk =  tpcds_household_demographics.hd_demo_sk
    AND ss_store_sk = s_store_sk
    AND tpcds_time_dim.t_hour = 15
    AND tpcds_time_dim.t_minute >= 30
    AND tpcds_household_demographics.hd_dep_count = 7
    AND tpcds_store.s_store_name = 'ese'
ORDER BY COUNT(*)
LIMIT 100