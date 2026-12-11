package saturn.mem

import chisel3._
import chisel3.util._
import org.chipsalliance.cde.config._
import freechips.rocketchip.rocket._
import freechips.rocketchip.util._
import freechips.rocketchip.tile._
import freechips.rocketchip.tilelink._
import freechips.rocketchip.diplomacy._

import saturn.common._

class TLInterface(tagBits: Int)(implicit p: Parameters) extends LazyModule()(p) with HasCoreParameters {
  val node = TLClientNode(Seq(TLMasterPortParameters.v1(Seq(TLMasterParameters.v1(
    name      = s"Core ${tileId} Vector Load",
    sourceId  = IdRange(0, 1 << tagBits)
  )))))
  override lazy val module = new Impl
  class Impl extends LazyModuleImp(this) {

    val (out, edge) = node.out(0)

    val widthBytes = edge.slave.beatBytes
    val offBits = log2Ceil(widthBytes)

    val io = IO(new Bundle {
      val busy = Output(Bool())
      val req = Flipped(Decoupled(new MemRequest(widthBytes, tagBits)))
      val resp = Valid(new MemResponse(widthBytes, tagBits))
    })

    val inflights = RegInit(0.U(tagBits.W))
    when (out.a.fire || out.d.fire) {
      inflights := inflights + out.a.fire - out.d.fire
    }
    io.busy := inflights =/= 0.U

    io.req.ready := out.a.ready
    out.a.valid := io.req.valid
    out.a.bits := Mux(io.req.bits.store,
      edge.Put(
        io.req.bits.tag,
        (io.req.bits.addr >> offBits) << offBits,
        log2Ceil(widthBytes).U,
        io.req.bits.data,
        io.req.bits.mask)._2,
      edge.Get(
        io.req.bits.tag,
        (io.req.bits.addr >> offBits) << offBits,
        log2Ceil(widthBytes).U)._2
    )

    out.d.ready := true.B
    io.resp.valid := out.d.valid
    io.resp.bits.data := out.d.bits.data
    io.resp.bits.tag := out.d.bits.source
  }
}


class TLCoalescer(implicit p: Parameters) extends LazyModule()(p) with HasCoreParameters with HasVectorParams {
  val node = new TLAdapterNode(
    clientFn  = { case c => c },
    managerFn = { case m => m }
  ) {
    override def circuitIdentity = !coalesceStoreLoad
  }

  lazy val module = new Impl
  class Impl extends LazyModuleImp(this) {
    (node.in zip node.out) foreach { case ((in, edgeIn), (out, edgeOut)) =>
      if (coalesceStoreLoad) {

        // Outgoing A-channel requests

        val a_buffer = RegInit(0.U.asTypeOf(in.a.bits))
        val a_buffer_valid = RegInit(false.B)

        val coalesce = a_buffer_valid &&
          in.a.valid &&
          a_buffer.opcode === in.a.bits.opcode &&
          a_buffer.param === in.a.bits.param &&
          a_buffer.size === log2Ceil(dLenB).U &&
          in.a.bits.size === log2Ceil(dLenB).U &&
          in.a.bits.address === a_buffer.address + dLenB.U &&
          a_buffer.mask === ((BigInt(1) << dLenB) - 1).U && // TODO: This mask approach is too hardcoded, it only works when the bus is 2 * DLEN
          in.a.bits.mask === (((BigInt(1) << dLenB) - 1) << dLenB).U &&
          in.a.bits.source === a_buffer.source + 1.U &&
          a_buffer.corrupt === in.a.bits.corrupt
        
        val merged = WireInit(a_buffer)

        when (coalesce) {
          merged.size := (log2Ceil(dLenB) + 1).U
          merged.mask := ((BigInt(1) << (2 * dLenB)) - 1).U
          merged.data := Cat(in.a.bits.data(2 * dLen - 1, dLen), a_buffer.data(dLen - 1, 0))
        }

        out.a.bits := merged
        out.a.valid := a_buffer_valid
        in.a.ready := out.a.ready || !a_buffer_valid

        when (out.a.fire) {
          a_buffer_valid := false.B
        }

        when (in.a.fire) {
          a_buffer := in.a.bits
          a_buffer_valid := !coalesce
        }

        // Incoming D-channel responses

        val d_buffer = RegInit(0.U.asTypeOf(in.d.bits))
        val d_buffer_2 = RegInit(0.U.asTypeOf(in.d.bits))
        val d_buffer_valid = RegInit(false.B)
        val d_buffer_valid_2 = RegInit(false.B)

        val decoalesce = out.d.bits.size === (log2Ceil(dLenB) + 1).U

        val resp_first_half = WireInit(out.d.bits)
        val resp_second_half = WireInit(out.d.bits)

        when (out.d.fire && decoalesce) {
          resp_first_half.size := log2Ceil(dLenB).U
          resp_first_half.data := out.d.bits.data

          resp_second_half.size := log2Ceil(dLenB).U
          resp_second_half.data := out.d.bits.data
          resp_second_half.source := out.d.bits.source + 1.U
        }

        in.d.bits := d_buffer
        in.d.valid := d_buffer_valid
        out.d.ready := (in.d.ready && !d_buffer_valid_2) || !d_buffer_valid

        when (in.d.fire) {
          d_buffer := d_buffer_2
          d_buffer_valid := d_buffer_valid_2
          d_buffer_valid_2 := false.B
        }

        when (out.d.fire) {
          d_buffer := resp_first_half
          d_buffer_2 := resp_second_half
          d_buffer_valid := true.B
          d_buffer_valid_2 := decoalesce
        }

      } else {
        out.a <> in.a
        in.d <> out.d
      }
    }
  }
}


class TLSplitInterface(implicit p: Parameters) extends LazyModule()(p) with HasCoreParameters with HasVectorParams {

  val reader = LazyModule(new TLInterface(dmemTagBits))
  val writer = LazyModule(new TLInterface(dmemTagBits))

  val readerWidth = TLWidthWidget(mLenB) := reader.node
  val writerWidth = TLWidthWidget(mLenB) := writer.node

  val readerCoalescer = LazyModule(new TLCoalescer)
  val writerCoalescer = LazyModule(new TLCoalescer)

  val arb = LazyModule(new TLXbar)
  def node = arb.node
  def edge = arb.node.edges.out(0)

  arb.node := readerCoalescer.node := readerWidth
  arb.node := writerCoalescer.node := writerWidth

  override lazy val module = new Impl
  class Impl extends LazyModuleImp(this) {
    val io = IO(new Bundle {
      val vec = Flipped(new VectorMemIO)
      val mem_busy = Output(Bool())
    })

    reader.module.io.req <> io.vec.load_req
    io.vec.load_resp <> reader.module.io.resp
    writer.module.io.req <> io.vec.store_req
    io.vec.store_ack <> writer.module.io.resp
    io.mem_busy := reader.module.io.busy || writer.module.io.busy
  }
}
