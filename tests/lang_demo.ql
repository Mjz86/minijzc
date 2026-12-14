# the qhi lang demo -- the sane basic surface over the multi-exit
# IR . every block below is MINTED by the lowering ( :list shows
# them ) ; the throwing call IS the multi-exit instruction , e is
# the edge-defined error value ( the one-arg unpack phi ) .
#
#   x = 7  ->  may_throw ( 7 ) is normal ( 7 < 90 ) : y = 8 on the
#   normal edge , z = 9 , the print of z then x . the throw edge
#   would land in the catch with e = the input ( 95 takes it -- try
#   changing the 7 ) .

fn main() {
  var x = 7
  var y = may_throw(x) catch e {
    print e          # the edge-defined error value
    return           # the arm returns -- without it y is only
  }                  # maybe-initialized after ( the check reports )
  print y + 1
  print x
}
