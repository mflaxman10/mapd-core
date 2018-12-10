select
  sender_id,
  origin,
  count(*) val
from
  ##TAB##
group by
  sender_id,
  origin
order by
  val desc
limit
  5
